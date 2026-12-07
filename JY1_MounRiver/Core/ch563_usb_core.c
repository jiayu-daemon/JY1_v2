#include "ch563_usb_core.h"
#include "usbd_cdc.h"
#include "jy1_dbg.h"

#define reg_w(a, v) do { *(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v); } while (0)
#define CH563_USB_BASE  0x00404000u
#define OFF_DEV_CONTROL 0x140u

void udc_pullup(uint8_t on)
{
#if JY1_VIRTUAL_BOARD
    JY1_I("udc_pullup(%u) [虚拟板: 仅打印]", on);
    if (on) usbd_cdc_virtual_attach();      /* 虚拟板：拉上拉即“枚举完成” */
#else
    /* TODO(VIRT): CH563 设备模式总控, 手册例程 0x24 */
    reg_w(CH563_USB_BASE + OFF_DEV_CONTROL, on ? 0x00000024u : 0x00000000u);
#endif
}

void USBHS_IRQHandler(void)
{
    /* TODO(VIRT): 读 INT_GROP2(0x14C)
     *   bit0 USBRST  → usbd_cdc_isr_reset()
     *   SETUP 就绪   → 从 0x1D0 按字读 8 字节 → usbd_cdc_isr_setup()
     *   SET_CONFIG   → usbd_cdc_isr_set_config(1)
     *   EP2 OUT 到包 → usbd_cdc_isr_out(buf, len)
     *   bit7 DMA_CMPLT → usbd_cdc_isr_in_done(); 写1清标志
     *   bit8 DMA_ERR → DMA_ABORT + FIFO FFRST            */
    JY1_D("USBHS IRQ (虚拟板占位)");
}
