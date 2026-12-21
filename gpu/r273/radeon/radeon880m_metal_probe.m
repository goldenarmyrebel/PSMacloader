// Original, read-only acceptance probe. No kernel installs or display mode changes.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <dispatch/dispatch.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "radeon880m_probe_core.h"

static uint32_t property(io_registry_entry_t entry, CFStringRef key)
{
    uint32_t value = UINT32_MAX;
    CFTypeRef v = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    if (v && CFGetTypeID(v) == CFDataGetTypeID()) {
        CFDataRef data = (CFDataRef)v;
        CFIndex n = CFDataGetLength(data);
        if (n >= 2) {
            const UInt8 *bytes = CFDataGetBytePtr(data);
            value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8);
            if (n >= 4) value |= ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
        }
    } else if (v && CFGetTypeID(v) == CFNumberGetTypeID()) {
        int64_t number = -1;
        if (CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &number) &&
            number >= 0 && number <= UINT32_MAX) value = (uint32_t)number;
    }
    if (v) CFRelease(v);
    return value;
}

static PciId pci_id(uint64_t registry_id)
{
    PciId result = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    if (!registry_id) return result;
    CFMutableDictionaryRef match = IORegistryEntryIDMatching(registry_id);
    if (!match) return result;
    io_registry_entry_t node = IOServiceGetMatchingService(kIOMainPortDefault, match);
    for (unsigned depth = 0; node && depth < 16; ++depth) {
        if (IOObjectConformsTo(node, "IOPCIDevice")) {
            result = (PciId){
                property(node, CFSTR("vendor-id")),
                property(node, CFSTR("device-id")),
                property(node, CFSTR("subsystem-vendor-id")),
                property(node, CFSTR("subsystem-id"))
            };
            break;
        }
        io_registry_entry_t parent = IO_OBJECT_NULL;
        kern_return_t status = IORegistryEntryGetParentEntry(node, kIOServicePlane, &parent);
        IOObjectRelease(node);
        node = status == KERN_SUCCESS ? parent : IO_OBJECT_NULL;
    }
    if (node) IOObjectRelease(node);
    return result;
}

static int run_probe(id<MTLDevice> gpu)
{
    NSUInteger n = probe_pixels;
    NSString *source =
        @"#include <metal_stdlib>\n"
         "using namespace metal;\n"
         "kernel void pattern(device uint *out [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
         "    out[i] = (0x13579bdfu ^ (i * 2654435761u)) + i;\n"
         "}\n"
         "vertex float4 cover(uint i [[vertex_id]]) {\n"
         "    return float4(i == 1 ? 3.0f : -1.0f, i == 2 ? 3.0f : -1.0f, 0, 1);\n"
         "}\n"
         "fragment uint4 unpackWord(float4 pos [[position]], device const uint *words [[buffer(0)]],\n"
         "                          constant uint &stride [[buffer(1)]]) {\n"
         "    uint v = words[uint(pos.y) * stride + uint(pos.x)];\n"
         "    return uint4(v, v >> 8, v >> 16, v >> 24) & 255u;\n"
         "}\n";
    NSError *error = nil;
    id<MTLLibrary> lib = [gpu newLibraryWithSource:source options:nil error:&error];
    id<MTLFunction> fn = [lib newFunctionWithName:@"pattern"];
    if (!fn) {
        fprintf(stderr, "FAIL shader: %s\n", error.localizedDescription.UTF8String ?: "no function");
        return 2;
    }
    id<MTLComputePipelineState> pipeline = [gpu newComputePipelineStateWithFunction:fn error:&error];
    if (!pipeline) {
        fprintf(stderr, "FAIL pipeline: %s\n", error.localizedDescription.UTF8String ?: "unknown");
        return 2;
    }
    id<MTLBuffer> buffer = [gpu newBufferWithLength:n * sizeof(uint32_t)
                                            options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [gpu newCommandQueue];
    id<MTLCommandBuffer> command = [queue commandBuffer];
    if (!buffer.contents || !command) {
        fputs("FAIL buffer or queue\n", stderr);
        return 2;
    }
    uint32_t *word = buffer.contents;
    for (NSUInteger i = 0; i < n; ++i) word[i] = 0xdeadbeefu;
    id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
    const NSUInteger width = 16;
    if (!encoder || pipeline.maxTotalThreadsPerThreadgroup < width) {
        fputs("FAIL compute encoder or threadgroup limit\n", stderr);
        return 2;
    }
    [encoder setComputePipelineState:pipeline];
    [encoder setBuffer:buffer offset:0 atIndex:0];
    [encoder dispatchThreadgroups:MTLSizeMake(n / width, 1, 1)
            threadsPerThreadgroup:MTLSizeMake(width, 1, 1)];
    [encoder endEncoding];
    // Keep compute, draw and blit on one tracked command buffer. No CPU upload
    // between passes and no dependency on window server or a display surface.
    MTLRenderPipelineDescriptor *desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [lib newFunctionWithName:@"cover"];
    desc.fragmentFunction = [lib newFunctionWithName:@"unpackWord"];
    desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Uint;
    if (!desc.vertexFunction || !desc.fragmentFunction) return 2;
    id<MTLRenderPipelineState> draw = [gpu newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!draw) {
        fprintf(stderr, "FAIL render pipeline: %s\n", error.localizedDescription.UTF8String ?: "unknown");
        return 2;
    }
    MTLTextureDescriptor *td = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Uint
        width:probe_width height:probe_height mipmapped:NO];
    td.storageMode = MTLStorageModePrivate;
    td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [gpu newTextureWithDescriptor:td];
    id<MTLBuffer> pixels = [gpu newBufferWithLength:n * 4 options:MTLResourceStorageModeShared];
    if (!target || !pixels.contents) {
        fputs("FAIL render target or readback buffer\n", stderr);
        return 2;
    }
    memset(pixels.contents, 0xa5, n * 4);
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> render = [command renderCommandEncoderWithDescriptor:pass];
    if (!render) { fputs("FAIL render encoder\n", stderr); return 2; }
    const uint32_t stride = probe_width;
    [render setRenderPipelineState:draw];
    [render setFragmentBuffer:buffer offset:0 atIndex:0];
    [render setFragmentBytes:&stride length:sizeof stride atIndex:1];
    [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [render endEncoding];
    id<MTLBlitCommandEncoder> blit = [command blitCommandEncoder];
    if (!blit) { fputs("FAIL blit encoder\n", stderr); return 2; }
    [blit copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(probe_width, probe_height, 1)
                 toBuffer:pixels destinationOffset:0 destinationBytesPerRow:probe_width * 4
                 destinationBytesPerImage:0];
    [blit endEncoding];
    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    [command addCompletedHandler:^(id<MTLCommandBuffer> ignored) {
        (void)ignored;
        dispatch_semaphore_signal(finished);
    }];
    [command commit];
    if (dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC))) {
        fputs("FAIL GPU completion timeout\n", stderr);
        return 2;
    }
    if (command.status != MTLCommandBufferStatusCompleted) {
        fprintf(stderr, "FAIL command status=%lu: %s\n", (unsigned long)command.status,
                command.error.localizedDescription.UTF8String ?: "unknown");
        return 2;
    }
    const size_t bad = first_bad_word(word, n);
    if (bad != n) {
        fprintf(stderr, "FAIL readback[%zu]=%08x expected=%08x\n",
                bad, word[bad], probe_expected((uint32_t)bad));
        return 2;
    }
    const size_t pixel = first_bad_pixel(pixels.contents);
    if (pixel != n) {
        fprintf(stderr, "FAIL RGBA pixel (%zu,%zu)\n", pixel % probe_width, pixel / probe_width);
        return 2;
    }
    double start = command.GPUStartTime, end = command.GPUEndTime;
    if (valid_gpu_clock(start, end)) {
        printf("PASS compute + render + blit validated, GPU time=%.6f s\n", end - start);
        return 0;
    }
    puts("INCONCLUSIVE compute and pixels validated without valid Metal GPU timestamps");
    return 3;
}

int main(int argc, const char *argv[])
{
    const bool virt = argc == 2 && !strcmp(argv[1], "--virtio");
    if (argc != 1 && !virt) {
        fputs("usage: metal-probe [--virtio]\n", stderr);
        return 1;
    }
    const char *target = virt ? "QEMU VirtIO GPU" : "Zenbook Radeon";
    printf("Target %s\n", target);
    @autoreleasepool {
        id<MTLDevice> match = nil;
        unsigned matches = 0;
        for (id<MTLDevice> gpu in MTLCopyAllDevices()) {
            PciId p = pci_id(gpu.registryID);
            printf("Metal device=%s registry=%llx pci=%04x:%04x subsystem=%04x:%04x\n",
                   gpu.name.UTF8String ?: "?", (unsigned long long)gpu.registryID,
                   p.vendor, p.device, p.subvendor, p.subsystem);
            if (virt ? virtio_vga(p) : zenbook(p)) { match = gpu; ++matches; }
        }
        if (matches != 1) {
            printf("SKIP expected one %s match, found %u\n", target, matches);
            return 4;
        }
        return run_probe(match);
    }
}
