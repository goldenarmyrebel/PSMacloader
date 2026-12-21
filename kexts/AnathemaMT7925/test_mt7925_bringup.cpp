#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "mt7925_bringup.h"
using namespace mt7925;

struct Model {
    std::map<uint32_t, uint32_t> reg;
    std::vector<std::pair<uint32_t, uint32_t>> writes;
    unsigned slept = 0, ownAfter = 1;            // the sync bit follows a request after this many tries
    unsigned setTries = 0, clrTries = 0;
    bool wfsysInit = true;
};
// chip-bus registers reach BAR0 through the fixed map: LPCTL 0x7c060010 -> 0xe0010, MISC 0x7c0600f0 -> 0xe00f0, WFSYS -> 0xf0140
static const uint32_t LPCTL = 0xe0010, MISC = 0xe00f0, WFSYS = 0xf0140;
static uint32_t mrd(void *c, uint32_t o) { Model *m = (Model *)c; auto i = m->reg.find(o); return i == m->reg.end() ? 0 : i->second; }
static void mwr(void *c, uint32_t o, uint32_t v) {
    Model *m = (Model *)c;
    m->writes.push_back({o, v});
    if (o == LPCTL) {
        if (v & PCIE_LPCR_HOST_SET_OWN) { if (++m->setTries >= m->ownAfter) m->reg[o] |= PCIE_LPCR_HOST_OWN_SYNC; }
        else if (v & PCIE_LPCR_HOST_CLR_OWN) { if (++m->clrTries >= m->ownAfter) m->reg[o] &= ~PCIE_LPCR_HOST_OWN_SYNC; }
        return;
    }
    m->reg[o] = v;
    if (o == WFSYS && (v & WFSYS_SW_RST_B) && m->wfsysInit) m->reg[o] |= WFSYS_SW_INIT_DONE;
}
static void msl(void *c, unsigned ms) { ((Model *)c)->slept += ms; }
struct Lines { std::vector<std::string> v; };
static void say(void *ctx, const char *s, int r) { ((Lines *)ctx)->v.push_back(std::string(s) + ":" + std::to_string(r)); }

int main() {
    // own: the card answers at once
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Lines l; Log lg; lg.ctx = &l; lg.fn = say;
      m.reg[LPCTL] = 0;
      assert(ownFirmware(c, lg) == kOk && (m.reg[LPCTL] & PCIE_LPCR_HOST_OWN_SYNC) && m.writes[0] == std::make_pair(LPCTL, (uint32_t)PCIE_LPCR_HOST_SET_OWN));
      assert(ownDriver(c, lg) == kOk && !(m.reg[LPCTL] & PCIE_LPCR_HOST_OWN_SYNC));
      assert(l.v.size() == 2 && l.v[0] == "firmware own:0" && l.v[1] == "driver own:0");
    }
    // slow: two tries, still fine; never: ten tries of 50 ms each, then timeout
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Log lg; m.ownAfter = 3; assert(ownFirmware(c, lg) == kOk && m.setTries == 3); }
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Lines l; Log lg; lg.ctx = &l; lg.fn = say; m.ownAfter = 99;
      assert(ownFirmware(c, lg) == kTimeout && m.setTries == kOwnRetries && m.slept == kOwnRetries * 50 && l.v.back() == "firmware own:-60"); }
    // prepare: the whole order, with the reads and writes that matter
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Lines l; Log lg; lg.ctx = &l; lg.fn = say;
      m.reg[WFSYS] = WFSYS_SW_RST_B;
      m.reg[0x1c0200] = 0x7925;   // MT_HW_CHIPID 0x70010200 is not in the fixed map: it goes through the L1 window at 0x130200
      m.reg[0x130200] = 0x7925; m.reg[0x130204] = 0x8a00;
      Identity id{};
      assert(prepare(c, lg, &id) == kOk);
      assert(id.chipId == 0x7925 && id.rev == 0x8a00 && id.full() == (0x7925u << 16 | 0x00));
      assert(l.v[0] == "firmware own:0" && l.v[1] == "driver own:0" && l.v.back() == "wfsys reset:0");
      assert(m.reg[MT_WFDMA0_HOST_INT_ENA] == 0 && m.reg[0x10188] == 0xff);       // PCIe MAC at BAR0 0x10188, direct
      // the EMI control register (0x18011100) goes through the L1 window too: bit 1 set
      assert(m.reg[0x130000 + 0x1100] & MT_HW_EMI_CTL_SLPPROT_EN);
      // the order: firmware own before driver own before the reset before the interrupt writes
      size_t iOwn = 0, iRst = 0, iInt = 0, n = 0;
      for (auto &w : m.writes) { ++n; if (w.first == LPCTL && !iOwn) iOwn = n; if (w.first == WFSYS && !iRst) iRst = n; if (w.first == 0x10188) iInt = n; }
      assert(iOwn && iRst > iOwn && iInt > iRst);
    }
    // a reset that never finishes stops prepare, and nothing after it is written
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Lines l; Log lg; lg.ctx = &l; lg.fn = say; m.wfsysInit = false;
      Identity id{}; assert(prepare(c, lg, &id) == kTimeout && l.v.back() == "wfsys reset:-60" && m.reg.find(0x10188) == m.reg.end()); }
    // mcu init and the firmware-ready wait
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Log lg; assert(mcuInit(c, lg) == kOk && (m.reg[0x10194] & MT_PCIE_MAC_PM_L0S_DIS)); }
    { Model m; Chip c; c.bus = {&m, mrd, mwr, msl}; Lines l; Log lg; lg.ctx = &l; lg.fn = say;
      m.reg[MISC] = 3; assert(waitFirmwareReady(c, lg) == kOk);
      m.reg[MISC] = 1; m.slept = 0; assert(waitFirmwareReady(c, lg) == kTimeout && m.slept == 1500 && l.v.back() == "firmware ready:-60"); }
    puts("ok");
    return 0;
}
