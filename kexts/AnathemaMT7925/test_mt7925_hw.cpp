#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "mt7925_hw.h"
using namespace mt7925;

struct Model {
    std::map<uint32_t, uint32_t> reg;                 // BAR0 offset -> value
    std::vector<std::pair<uint32_t, uint32_t>> writes;
    unsigned slept = 0;
    bool initDoneWorks = true, dmaIdles = true;
    uint32_t get(uint32_t o) { auto i = reg.find(o); return i == reg.end() ? 0 : i->second; }
};
static uint32_t mrd(void *c, uint32_t o) {
    Model *m = (Model *)c;
    uint32_t v = m->get(o);
    if (o == 0xd4208 && !m->dmaIdles) v |= GLO_TX_DMA_BUSY;   // WFDMA0_GLO_CFG at 0xd4000+0x208 ... mapped below
    return v;
}
static void mwr(void *c, uint32_t o, uint32_t v) {
    Model *m = (Model *)c;
    m->writes.push_back({o, v});
    m->reg[o] = v;
    if (o == 0xf0140 && (v & WFSYS_SW_RST_B) && m->initDoneWorks) m->reg[o] |= WFSYS_SW_INIT_DONE;   // reset released: init done
    if (o == 0xf0140 && !(v & WFSYS_SW_RST_B)) m->reg[o] &= ~WFSYS_SW_INIT_DONE;
}
static void msl(void *c, unsigned ms) { ((Model *)c)->slept += ms; }
static Chip make(Model &m) { Chip c; c.bus = {&m, mrd, mwr, msl}; return c; }

int main() {
    // BAR0 offsets pass straight through; the fixed map
    { Model m; Chip c = make(m);
      assert(c.addr(0x1000) == 0x1000 && c.addr(0x1fffff) == 0x1fffff);
      assert(c.addr(0x7c000140) == 0xf0140);                          // WFSYS_SW_RST_B in the CONN_INFRA window
      assert(c.addr(0x54000120) == 0x2120);                           // WFDMA_DUMMY_CR
      assert(c.addr(0x7c024000 + 0x2b4) == 0xd42b4 && m.writes.empty());   // inside the 'CONN_INFRA, wfdma' window: no remap
    }
    // L1: a chip-bus address outside the table is shown through the 64 KiB window at 0x130000
    { Model m; Chip c = make(m); m.reg[MT_HIF_REMAP_L1] = 0x00001234;
      const uint32_t o = c.addr(MT_HW_CHIPID);                        // 0x70010200
      assert(o == 0x130200);
      assert(m.get(MT_HIF_REMAP_L1) == (0x7001u << 16 | 0x1234));     // the low half is kept
      assert(c.backupL1 == 0x00001234);
      m.writes.clear();
      assert(c.addr(0x1000) == 0x1000 && m.writes.empty());           // a BAR0 offset does not restore (Linux: restore is after the < 0x200000 test)
      assert(c.addr(0x7c000140) == 0xf0140);                          // a fixed-map address does, and puts the window back
      assert(m.get(MT_HIF_REMAP_L1) == 0x00001234 && c.backupL1 == 0);
    }
    // L2: the rest
    { Model m; Chip c = make(m); m.reg[MT_HIF_REMAP_L1] = 0x5;
      const uint32_t o = c.addr(0x90000000);
      assert(o == MT_HIF_REMAP_BASE_L1);
      assert(m.get(MT_HIF_REMAP_L1) == (0x1850u << 16 | 5) && m.get(MT_HIF_REMAP_L2) == 0x90000000 && c.backupL2 == 5);
    }
    // quirk kept from Linux: ofs == size still matches
    { Model m; Chip c = make(m); assert(c.addr(0x54000000 + 0x1000) == 0x2000 + 0x1000); }

    // WFSYS reset: clear, 50 ms, set, init done
    { Model m; Chip c = make(m); m.reg[0xf0140] = WFSYS_SW_RST_B;
      assert(wfsysReset(c) == kOk && m.slept == 50 && m.writes.size() == 2);
      assert(m.writes[0].second == 0 && (m.writes[1].second & WFSYS_SW_RST_B));
    }
    { Model m; Chip c = make(m); m.initDoneWorks = false; assert(wfsysReset(c) == kTimeout && m.slept == 50 + 500); }

    // DMA disable
    { Model m; Chip c = make(m);
      m.reg[MT_WFDMA0_GLO_CFG] = GLO_TX_DMA_EN | GLO_RX_DMA_EN | GLO_OMIT_TX_INFO | GLO_TX_WB_DDONE;
      assert(dmaDisable(c, false) == kOk);
      assert((m.get(MT_WFDMA0_GLO_CFG) & (GLO_TX_DMA_EN | GLO_RX_DMA_EN | GLO_OMIT_TX_INFO)) == 0);
      assert(m.get(MT_WFDMA0_GLO_CFG) & GLO_TX_WB_DDONE);            // other bits stay
      assert(m.get(MT_WFDMA0_RST) == 0);                              // no reset without force
      assert(m.get(0xd6004) & MT_DMASHDL_DMASHDL_BYPASS);             // DMASHDL bypass, through the fixed map
    }
    { Model m; Chip c = make(m); m.dmaIdles = false; assert(dmaDisable(c, true) == kTimeout && m.slept == 100); }
    { Model m; Chip c = make(m); m.reg[MT_WFDMA0_RST] = 0;
      assert(dmaDisable(c, true) == kOk && (m.get(MT_WFDMA0_RST) & (MT_WFDMA0_RST_DMASHDL_ALL_RST | MT_WFDMA0_RST_LOGIC_RST)) == (MT_WFDMA0_RST_DMASHDL_ALL_RST | MT_WFDMA0_RST_LOGIC_RST));
    }

    // DMA enable: the prefetch windows, pointer resets, config, interrupt mask
    { Model m; Chip c = make(m);
      const uint32_t irq = dmaEnable(c);
      assert(m.get(MT_WFDMA0_RX_RING_EXT_CTRL(0)) == 0x00000004 && m.get(MT_WFDMA0_RX_RING_EXT_CTRL(3)) == 0x00c00004);
      assert(m.get(MT_WFDMA0_TX_RING_EXT_CTRL(0)) == 0x01000010 && m.get(MT_WFDMA0_TX_RING_EXT_CTRL(3)) == 0x04000010);
      assert(m.get(MT_WFDMA0_TX_RING_EXT_CTRL(15)) == 0x05000004 && m.get(MT_WFDMA0_TX_RING_EXT_CTRL(16)) == 0x05400004);
      assert(m.get(MT_WFDMA0_RST_DTX_PTR) == 0xffffffffu && m.get(MT_WFDMA0_RST_DRX_PTR) == 0xffffffffu);
      const uint32_t glo = m.get(MT_WFDMA0_GLO_CFG);
      assert((glo & GLO_TX_DMA_EN) && (glo & GLO_RX_DMA_EN) && (glo & GLO_DMA_SIZE) == (3u << 4) && (glo & GLO_CLK_GAT_DIS));
      assert(m.get(MT_WFDMA0_INT_RX_PRI) == 0x0f00 && m.get(MT_WFDMA0_INT_TX_PRI) == 0x7f00);
      assert(m.get(0x2120) == MT_WFDMA_NEED_REINIT);                  // WFDMA_DUMMY_CR through the fixed map
      assert(m.get(0xd42b4) & MT7925_BIT(28));                        // UWFDMA0_GLO_CFG_EXT1 bit 28
      assert(irq == m.get(MT_WFDMA0_HOST_INT_ENA) && (irq & INT_MCU_CMD) && (irq & INT_RX_DONE_DATA) && (irq & INT_TX_DONE_FWDL));
      assert(irq == (INT_TX_DONE_ALL | INT_RX_DONE_DATA | INT_RX_DONE_WM | INT_MCU_CMD) && !(irq & INT_RX_DONE_WM2));
      assert(m.get(MT_MCU2HOST_SW_INT_ENA) & MT_MCU_CMD_WAKE_RX_PCIE);
      // the order that matters: the enable bits come after the config bits, and DMA starts before the interrupts
      size_t cfg = 0, en = 0, ie = 0, n = 0;
      for (auto &w : m.writes) { ++n; if (w.first == MT_WFDMA0_GLO_CFG) { if (!cfg) cfg = n; if (w.second & GLO_TX_DMA_EN) en = n; } if (w.first == MT_WFDMA0_HOST_INT_ENA) ie = n; }
      assert(cfg && en > cfg && ie > en);
    }
    // the table is in order of BAR0 offset only by accident; check that nothing maps outside the mappable 2 MiB but the remap
    for (const RegMap &r : kFixedMap) assert(r.maps + (r.size > 0x100000 ? 0 : r.size) <= 0x200000 || r.phys == 0);
    puts("ok");
    return 0;
}
