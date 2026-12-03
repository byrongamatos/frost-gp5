/* Included by the media BLE driver after ble_start. Main loop only.
 * Stop/resume BLE events without touching shared clocks or recalibrating RF.
 * A local OFF drops a connection; the phone will observe link loss.
 * on: 0 off, 1 peripheral (advertise, a phone or computer connects), 2 controller (scan for and connect to
 * a MIDI controller, media_ble_central.inc). */
void gp5_bt_set_enabled(int on)
{
    unsigned irq,now=ble.state==BLE_OFF?0u:frost_ble_mode?frost_ble_mode:1u;
    if(!frost_ble_ready || (unsigned)on==now)return;
    irq=gp5_irq_global_state();gp5_irq_global(0);
    BIT_SET(BLE+0x00,1u<<8,0);
    R32(BLE+0x0C)=0;R32(BT+0x0C)=0;
    clear_entry();ev.pending=0;
    R32(BLE+0x18)=0xFFFFFFFFu;R32(BT+0x18)=0xFFFFFFFFu;
    /* The core may have been stopped inside an event (a scan window is most of the time) or after a scheduling
     * error, which halts it for good (BLE+0x60 bit 6, seen after quick mode changes): its soft reset, registers
     * kept, so the next start finds it idle. */
    {unsigned k=0;R32(BLE+0x00)|=1u<<31;while((R32(BLE+0x00)&(1u<<31)) && ++k<10000u){}BIT_SET(BLE+0x00,1u<<31,0);}
    if(ble.state==BLE_CONNECTED){++ble.disconnects;ble.last_reason=0x16;}
    ble.state=BLE_OFF;frost_ble_mode=0;cen.role=0;cen.have=0;cen.att=0;cen.fault=0;cen.known=0;cen.map_valid=0;cen.fails=0;
    tx_reset();portq_head=portq_n=0;sxn=in_sx=0;
    cccd[0]=cccd[1]=0;ble.midi_notify=0;
    if(on){
        core_setup();adv_setup();cn.rxi=0;
        BIT_SET(BLE+0x00,1u<<8,1u<<8);
        frost_ble_mode=(unsigned)on;
        ble.state=BLE_ADVERTISING;adv_schedule(slot_now());
    }
    if(irq)gp5_irq_global(1);
}
