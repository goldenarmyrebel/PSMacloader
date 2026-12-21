/* vcn_dec_probe.c — VCN 4.0.5 (Strix Point / Radeon 880M) unified-queue decode probe.
 *
 * Host mode (Linux):
 *   cc -std=c11 -O2 -Wall -Wextra -Werror vcn_dec_probe.c -o vcn_dec_probe
 *   ./vcn_dec_probe --dry-run
 *
 * macOS hardware mode:
 *   ./vcn_dec_probe [--dry-run]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcn_v4_0_5_dec.h"

#ifdef __APPLE__
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include "andrm.h"
#include "amdgpu_drm.h"

#ifndef DRM_IOCTL_BASE
#define DRM_IOCTL_BASE 'd'
#endif
#ifndef DRM_IOW
#define DRM_IOW(nr, type)  _IOW(DRM_IOCTL_BASE, nr, type)
#endif
#ifndef DRM_IOR
#define DRM_IOR(nr, type)  _IOR(DRM_IOCTL_BASE, nr, type)
#endif
#ifndef DRM_IOWR
#define DRM_IOWR(nr, type) _IOWR(DRM_IOCTL_BASE, nr, type)
#endif
#ifndef DRM_IOCTL_AMDGPU_GEM_CREATE
#define DRM_IOCTL_AMDGPU_GEM_CREATE DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_GEM_CREATE, union drm_amdgpu_gem_create)
#define DRM_IOCTL_AMDGPU_GEM_MMAP   DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_GEM_MMAP, union drm_amdgpu_gem_mmap)
#define DRM_IOCTL_AMDGPU_CTX        DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_CTX, union drm_amdgpu_ctx)
#define DRM_IOCTL_AMDGPU_CS         DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_CS, union drm_amdgpu_cs)
#define DRM_IOCTL_AMDGPU_INFO       DRM_IOW(DRM_COMMAND_BASE + DRM_AMDGPU_INFO, struct drm_amdgpu_info)
#define DRM_IOCTL_AMDGPU_WAIT_CS    DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_WAIT_CS, union drm_amdgpu_wait_cs)
#define DRM_IOCTL_AMDGPU_GEM_VA     DRM_IOW(DRM_COMMAND_BASE + DRM_AMDGPU_GEM_VA, struct drm_amdgpu_gem_va)
#define DRM_IOCTL_AMDGPU_BO_LIST    DRM_IOWR(DRM_COMMAND_BASE + DRM_AMDGPU_BO_LIST, union drm_amdgpu_bo_list)
#define DRM_IOCTL_GEM_CLOSE         DRM_IOW(0x09, struct drm_gem_close)
#endif
#ifndef DRM_COMMAND_BASE
#define DRM_COMMAND_BASE 0x40
#endif
#ifndef AMDGPU_HW_IP_VCN_UNIFIED
#define AMDGPU_HW_IP_VCN_UNIFIED AMDGPU_HW_IP_VCN_ENC
#endif

struct vcn_bo {
	uint32_t handle;
	uint64_t size;
	uint64_t va;
	void *cpu;
};

static int bo_alloc_map(int fd, uint64_t size, uint64_t va, struct vcn_bo *bo)
{
	memset(bo, 0, sizeof *bo);
	union drm_amdgpu_gem_create gc;
	memset(&gc, 0, sizeof gc);
	gc.in.bo_size = size;
	gc.in.alignment = 4096;
	gc.in.domains = AMDGPU_GEM_DOMAIN_GTT;
	gc.in.domain_flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED | AMDGPU_GEM_CREATE_CPU_GTT_USWC;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_GEM_CREATE, &gc) != 0) {
		fprintf(stderr, "GEM_CREATE(%llu) failed: errno=%d (%s)\n",
		        (unsigned long long)size, errno, strerror(errno));
		return -1;
	}
	bo->handle = gc.out.handle;
	bo->size = size;
	bo->va = va;

	union drm_amdgpu_gem_mmap gm;
	memset(&gm, 0, sizeof gm);
	gm.in.handle = bo->handle;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_GEM_MMAP, &gm) != 0) {
		fprintf(stderr, "GEM_MMAP failed: errno=%d (%s)\n", errno, strerror(errno));
		return -1;
	}
	bo->cpu = andrm_mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)gm.out.addr_ptr);
	if (bo->cpu == MAP_FAILED) {
		fprintf(stderr, "andrm_mmap failed: errno=%d (%s)\n", errno, strerror(errno));
		bo->cpu = NULL;
		return -1;
	}
	memset(bo->cpu, 0, (size_t)size);

	struct drm_amdgpu_gem_va gv;
	memset(&gv, 0, sizeof gv);
	gv.handle = bo->handle;
	gv.operation = AMDGPU_VA_OP_MAP;
	gv.flags = AMDGPU_VM_PAGE_READABLE | AMDGPU_VM_PAGE_WRITEABLE | AMDGPU_VM_PAGE_EXECUTABLE;
	gv.va_address = va;
	gv.offset_in_bo = 0;
	gv.map_size = size;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_GEM_VA, &gv) != 0) {
		fprintf(stderr, "GEM_VA(0x%llx) failed: errno=%d (%s)\n",
		        (unsigned long long)va, errno, strerror(errno));
		return -1;
	}
	return 0;
}

static void bo_free(int fd, struct vcn_bo *bo)
{
	if (bo->va && bo->handle) {
		struct drm_amdgpu_gem_va gv;
		memset(&gv, 0, sizeof gv);
		gv.handle = bo->handle;
		gv.operation = AMDGPU_VA_OP_UNMAP;
		gv.va_address = bo->va;
		gv.map_size = bo->size;
		(void)andrm_ioctl(fd, DRM_IOCTL_AMDGPU_GEM_VA, &gv);
	}
	if (bo->cpu)
		andrm_munmap(bo->cpu, (size_t)bo->size);
	if (bo->handle) {
		struct drm_gem_close cl;
		memset(&cl, 0, sizeof cl);
		cl.handle = bo->handle;
		(void)andrm_ioctl(fd, DRM_IOCTL_GEM_CLOSE, &cl);
	}
	memset(bo, 0, sizeof *bo);
}

static uint32_t bo_list_create(int fd, const struct vcn_bo *bos, uint32_t nbos)
{
	struct drm_amdgpu_bo_list_entry entries[8];
	for (uint32_t i = 0; i < nbos; i++) {
		entries[i].bo_handle = bos[i].handle;
		entries[i].bo_priority = 0;
	}
	union drm_amdgpu_bo_list bl;
	memset(&bl, 0, sizeof bl);
	bl.in.operation = AMDGPU_BO_LIST_OP_CREATE;
	bl.in.bo_number = nbos;
	bl.in.bo_info_size = sizeof(struct drm_amdgpu_bo_list_entry);
	bl.in.bo_info_ptr = (uint64_t)(uintptr_t)entries;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_BO_LIST, &bl) != 0) {
		fprintf(stderr, "BO_LIST_CREATE failed: errno=%d (%s)\n", errno, strerror(errno));
		return 0;
	}
	return bl.out.list_handle;
}

static void bo_list_destroy(int fd, uint32_t list_handle)
{
	if (!list_handle)
		return;
	union drm_amdgpu_bo_list bl;
	memset(&bl, 0, sizeof bl);
	bl.in.operation = AMDGPU_BO_LIST_OP_DESTROY;
	bl.in.list_handle = list_handle;
	(void)andrm_ioctl(fd, DRM_IOCTL_AMDGPU_BO_LIST, &bl);
}

static int submit_and_wait(int fd, uint32_t ctx_id, uint32_t bo_list_handle, uint64_t ib_va, uint32_t ib_dwords, const char *label)
{
	struct drm_amdgpu_cs_chunk_ib ib_info;
	memset(&ib_info, 0, sizeof ib_info);
	ib_info.va_start = ib_va;
	ib_info.ib_bytes = ib_dwords * 4u;
	ib_info.ip_type = AMDGPU_HW_IP_VCN_UNIFIED;
	ib_info.ip_instance = 0;
	ib_info.ring = 0;

	struct drm_amdgpu_cs_chunk chunk;
	memset(&chunk, 0, sizeof chunk);
	chunk.chunk_id = AMDGPU_CHUNK_ID_IB;
	chunk.length_dw = sizeof(ib_info) / 4u;
	chunk.chunk_data = (uint64_t)(uintptr_t)&ib_info;

	uint64_t chunk_ptrs[1] = { (uint64_t)(uintptr_t)&chunk };
	union drm_amdgpu_cs cs;
	memset(&cs, 0, sizeof cs);
	cs.in.ctx_id = ctx_id;
	cs.in.bo_list_handle = bo_list_handle;
	cs.in.num_chunks = 1;
	cs.in.chunks = (uint64_t)(uintptr_t)chunk_ptrs;

	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_CS, &cs) != 0) {
		fprintf(stderr, "%s CS submit failed: errno=%d (%s)\n", label, errno, strerror(errno));
		return -1;
	}
	uint64_t seq = cs.out.handle;
	printf("%s submitted: seq=%llu (%u dwords)\n", label, (unsigned long long)seq, ib_dwords);

	for (int tries = 0; tries < 10; tries++) {
		union drm_amdgpu_wait_cs wc;
		memset(&wc, 0, sizeof wc);
		wc.in.handle = seq;
		wc.in.timeout = 2000000000ull;
		wc.in.ip_type = AMDGPU_HW_IP_VCN_UNIFIED;
		wc.in.ip_instance = 0;
		wc.in.ring = 0;
		wc.in.ctx_id = ctx_id;
		if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_WAIT_CS, &wc) != 0) {
			if (errno == ETIMEDOUT)
				continue;
			fprintf(stderr, "%s WAIT_CS failed: errno=%d (%s)\n", label, errno, strerror(errno));
			return -1;
		}
		if (wc.out.status == 0) {
			printf("%s WAIT_CS: COMPLETE (busy=0)\n", label);
			return 0;
		}
	}
	fprintf(stderr, "%s WAIT_CS: timed out\n", label);
	return -1;
}
#endif /* __APPLE__ */

static void dump_ib(const char *label, const uint32_t *ib, uint32_t n)
{
	printf("%s (%u dwords / %u bytes):\n", label, n, n * 4u);
	for (uint32_t i = 0; i < n; i++)
		printf("  [%02u] 0x%08x\n", i, ib[i]);
}

static int run_dry_run(void)
{
	uint8_t msg[512];
	uint32_t ib[64];
	const uint64_t msg_va = 0x0000000100100000ull;
	const uint64_t ctx_va = 0x0000000100200000ull;
	const uint64_t fb_va  = 0x0000000100300000ull;

	uint32_t mlen = vcn45_dec_build_create_msg(msg, sizeof msg, 1u,
	                                           VCN45_DEC_CODEC_H264_PERF, 1920u, 1080u);
	if (!mlen) {
		fprintf(stderr, "FAIL: vcn45_dec_build_create_msg\n");
		return 1;
	}
	struct vcn45_dec_ib_params p = { .msg_va = msg_va, .ctx_va = ctx_va, .fb_va = fb_va };
	uint32_t dw = vcn45_dec_build_ib(ib, 64u, &p);
	if (!dw || ib[0] != VCN45_ENGINE_INFO_SIZE || ib[1] != VCN45_ENGINE_INFO ||
	    ib[2] != VCN45_ENGINE_TYPE_DECODE || ib[3] != (dw - 3u) * 4u) {
		fprintf(stderr, "FAIL: CREATE IB header framing mismatch\n");
		return 1;
	}
	printf("CREATE msg: %u bytes (H.264 1920x1080)\n", mlen);
	dump_ib("CREATE IB", ib, dw);

	uint32_t dlen = vcn45_dec_build_destroy_msg(msg, sizeof msg, 1u, 2u);
	if (!dlen) {
		fprintf(stderr, "FAIL: vcn45_dec_build_destroy_msg\n");
		return 1;
	}
	struct vcn45_dec_ib_params dp = { .msg_va = msg_va, .fb_va = fb_va };
	uint32_t ddw = vcn45_dec_build_ib(ib, 64u, &dp);
	if (!ddw || ib[3] != (ddw - 3u) * 4u) {
		fprintf(stderr, "FAIL: DESTROY IB header framing mismatch\n");
		return 1;
	}
	printf("DESTROY msg: %u bytes\n", dlen);
	dump_ib("DESTROY IB", ib, ddw);
	printf("vcn_dec_probe --dry-run: OK\n");
	return 0;
}

#ifdef __APPLE__
static int run_hw_probe(void)
{
	int fd = andrm_open();
	if (fd < 0) {
		fprintf(stderr, "andrm_open failed: errno=%d (%s)\n", errno, strerror(errno));
		return 1;
	}
	struct anradeon_info info;
	memset(&info, 0, sizeof info);
	if (andrm_info(fd, &info) != 0) {
		fprintf(stderr, "andrm_info failed: errno=%d (%s)\n", errno, strerror(errno));
		andrm_close(fd);
		return 1;
	}
	printf("AnathemaRadeon ABI %u: PCI %04x:%04x sub %04x:%04x (%02x:%02x.%u)\n",
	       info.abi, info.vendor, info.device, info.subvendor, info.subdevice,
	       info.bus, info.slot, info.func);

	struct drm_amdgpu_info_hw_ip hip;
	memset(&hip, 0, sizeof hip);
	struct drm_amdgpu_info q;
	memset(&q, 0, sizeof q);
	q.return_pointer = (uint64_t)(uintptr_t)&hip;
	q.return_size = sizeof hip;
	q.query = AMDGPU_INFO_HW_IP_INFO;
	q.query_hw_ip.type = AMDGPU_HW_IP_VCN_UNIFIED;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_INFO, &q) != 0) {
		fprintf(stderr, "AMDGPU_INFO_HW_IP_INFO(VCN_UNIFIED) failed: errno=%d (%s)\n",
		        errno, strerror(errno));
		andrm_close(fd);
		return 1;
	}
	printf("VCN_UNIFIED: hw_ip_version=%u.%u available_rings=0x%x ib_start_align=%u ib_size_align=%u\n",
	       hip.hw_ip_version_major, hip.hw_ip_version_minor, hip.available_rings,
	       hip.ib_start_alignment, hip.ib_size_alignment);
	if (!hip.available_rings) {
		fprintf(stderr, "VCN_UNIFIED has 0 available rings\n");
		andrm_close(fd);
		return 1;
	}

	union drm_amdgpu_ctx ctx;
	memset(&ctx, 0, sizeof ctx);
	ctx.in.op = AMDGPU_CTX_OP_ALLOC_CTX;
	if (andrm_ioctl(fd, DRM_IOCTL_AMDGPU_CTX, &ctx) != 0) {
		fprintf(stderr, "CTX_ALLOC failed: errno=%d (%s)\n", errno, strerror(errno));
		andrm_close(fd);
		return 1;
	}
	uint32_t ctx_id = ctx.out.alloc.ctx_id;
	printf("allocated GPU ctx_id=%u\n", ctx_id);

	struct vcn_bo bo_msg = {0}, bo_ctx = {0}, bo_fb = {0}, bo_ib = {0};
	uint32_t bo_list = 0;
	int rc = 1;
	if (bo_alloc_map(fd, 4096, 0x100100000ull, &bo_msg) != 0 ||
	    bo_alloc_map(fd, 65536, 0x100200000ull, &bo_ctx) != 0 ||
	    bo_alloc_map(fd, 4096, 0x100300000ull, &bo_fb) != 0 ||
	    bo_alloc_map(fd, 4096, 0x100400000ull, &bo_ib) != 0)
		goto out;

	/* CREATE session (H.264 1920x1080) */
	uint32_t mlen = vcn45_dec_build_create_msg((uint8_t *)bo_msg.cpu, 4096, 1u,
	                                           VCN45_DEC_CODEC_H264_PERF, 1920u, 1080u);
	struct vcn45_dec_ib_params p = { .msg_va = bo_msg.va, .ctx_va = bo_ctx.va, .fb_va = bo_fb.va };
	uint32_t dw = vcn45_dec_build_ib((uint32_t *)bo_ib.cpu, 1024u, &p);
	if (!mlen || !dw) {
		fprintf(stderr, "failed to build CREATE msg/IB\n");
		goto out;
	}
	struct vcn_bo all_bos[4] = { bo_msg, bo_ctx, bo_fb, bo_ib };
	bo_list = bo_list_create(fd, all_bos, 4);
	if (!bo_list) goto out;
	printf("created bo_list_handle=%u (4 BOs)\n", bo_list);
	if (submit_and_wait(fd, ctx_id, bo_list, bo_ib.va, dw, "VCN CREATE") != 0)
		goto out;
	uint32_t *fb = (uint32_t *)bo_fb.cpu;
	printf("CREATE feedback[0..3]: 0x%08x 0x%08x 0x%08x 0x%08x\n", fb[0], fb[1], fb[2], fb[3]);

	/* DESTROY session */
	memset(bo_msg.cpu, 0, 4096);
	memset(bo_fb.cpu, 0, 4096);
	memset(bo_ib.cpu, 0, 4096);
	uint32_t dlen = vcn45_dec_build_destroy_msg((uint8_t *)bo_msg.cpu, 4096, 1u, 2u);
	struct vcn45_dec_ib_params dp = { .msg_va = bo_msg.va, .fb_va = bo_fb.va };
	uint32_t ddw = vcn45_dec_build_ib((uint32_t *)bo_ib.cpu, 1024u, &dp);
	if (!dlen || !ddw) {
		fprintf(stderr, "failed to build DESTROY msg/IB\n");
		goto out;
	}
	if (submit_and_wait(fd, ctx_id, bo_list, bo_ib.va, ddw, "VCN DESTROY") != 0)
		goto out;
	printf("DESTROY feedback[0..3]: 0x%08x 0x%08x 0x%08x 0x%08x\n", fb[0], fb[1], fb[2], fb[3]);
	printf("VCN 4.0.5 Layer 2 probe: PASS\n");
	rc = 0;

out:
	bo_list_destroy(fd, bo_list);
	bo_free(fd, &bo_ib);
	bo_free(fd, &bo_fb);
	bo_free(fd, &bo_ctx);
	bo_free(fd, &bo_msg);
	memset(&ctx, 0, sizeof ctx);
	ctx.in.op = AMDGPU_CTX_OP_FREE_CTX;
	ctx.in.ctx_id = ctx_id;
	(void)andrm_ioctl(fd, DRM_IOCTL_AMDGPU_CTX, &ctx);
	andrm_close(fd);
	return rc;
}
#endif

int main(int argc, char **argv)
{
	if (argc > 1 && strcmp(argv[1], "--dry-run") == 0)
		return run_dry_run();
#ifdef __APPLE__
	return run_hw_probe();
#else
	printf("non-macOS host: running --dry-run\n");
	return run_dry_run();
#endif
}
