static void moritz_make_ack(uint8_t *ack,const uint8_t *enc)
{
  ack[0]=11;ack[1]=enc[1];ack[2]=0;ack[3]=2;
  memcpy(ack+4,enc+7,3);memcpy(ack+7,enc+4,3);ack[10]=ack[11]=0;
}
#ifdef CUBE_RX_PIPELINE
/* Admission only: formatting and the ACK timer never run inside SPI service. */
static uint8_t moritz_rx_ack(const uint8_t *p,uint32_t captured)
{
  uint8_t type=p[3];
  if(!(((autoAckAddr[0]|autoAckAddr[1]|autoAckAddr[2]) &&
        (type==0x30 || type==0x40 || type==0x50) && !memcmp(p+7,autoAckAddr,3)) ||
       ((fakeWallThermostatAddr[0]|fakeWallThermostatAddr[1]|fakeWallThermostatAddr[2]) &&
        p[0]==11 && type==0x40 && !memcmp(p+7,fakeWallThermostatAddr,3))))return 0;
  if(moritz_ack_pending)return 2;
  moritz_make_ack(moritz_ack,p);moritz_ack_pending=1;moritz_ack_ready=captured+3;
  return 1;
}
#endif
