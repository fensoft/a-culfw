/* Copyright Telekatz, 2015. GPL v2. Recovery networking and staged updates, 2026. */
#include "board.h"
#include "recovery.h"
#include <pio/pio.h>
#include <aic/aic.h>
#include <pit/pit.h>
#include <rstc/rstc.h>
#include <flash/flashd.h>
#include <avr/eeprom.h>
#include <avr/interrupt.h>
#include <usb/device/core/USBD.h>
#include <usb/device/massstorage/MSDDriver.h>
#include <usb/device/massstorage/MSDLun.h>
#include "hal_gpio.h"
#include "led.h"
#include "cube_watchdog.h"
#include "cube_retained.h"
#include "recovery_board.inc"
#include "recovery_trial.inc"
#include "recovery_handoff.inc"

volatile unsigned int timestamp;
unsigned int boot_request;
static MSDLun lun;
static unsigned char msd_buffer[512];
void recovery_network_init(int storage_ok);
void recovery_network_task(void);
#if defined(CUBE_AUTO_RECOVERY) && defined(CUBE_INCIDENT_JOURNAL)
int cube_recovery_boot_prepare(uint32_t reset);
#endif
/* Called before C initialization: only constants and peripheral access here. */
unsigned int checkbootloader(void) {
  unsigned char request = *(volatile unsigned char *)AT91C_ISRAM;
#ifdef CUBE_AUTO_RECOVERY
  uint8_t failures=cube_boot_guard_enter((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS,
                                         AT91C_BASE_RSTC->RSTC_RSR);
#endif
  AT91C_BASE_PMC->PMC_PCER = 1u << AT91C_ID_PIOA;
  AT91C_BASE_PIOA->PIO_PER = BOOTLOADER_PIN;
  AT91C_BASE_PIOA->PIO_PPUER = BOOTLOADER_PIN;
  return request == 0xaa || !(AT91C_BASE_PIOA->PIO_PDSR & BOOTLOADER_PIN)
#ifdef CUBE_AUTO_RECOVERY
         || failures>=3
#endif
         ;
}
static void jump_to_application(void) {
  cube_recovery_watchdog_progress();
  recovery_handoff_prepare();
  ((void (*)(void))REC_APP_START)();
  while (1);
}
void ISR_Pit(void) {
  if(PIT_GetStatus() & AT91C_PITC_PITS) timestamp += PIT_GetPIVR() >> 20;
}
static void configure_pit(void) {
  PIT_Init(1000, BOARD_MCK / 1000000);
  AIC_DisableIT(AT91C_ID_SYS);
  AIC_ConfigureIT(AT91C_ID_SYS, AT91C_AIC_PRIOR_LOWEST, ISR_Pit);
  AIC_EnableIT(AT91C_ID_SYS); PIT_EnableIT(); PIT_Enable();
}
void USBDCallbacks_Resumed(void) {}
void USBDCallbacks_Suspended(void) {}
int main(void) {
  uint32_t blink=0,activity=0,progress=0,pending_since=0,poll=0;
  int app_valid;
  recovery_trial_init();
#ifdef CUBE_RECOVERY_TRIAL
  boot_request = 1; /* Never hand off and disable the diagnostic timer. */
#endif
  TRIAL_STAGE(2);
  recovery_board_init();
  TRIAL_STAGE(3);
#if !defined(CUBE_AUTO_RECOVERY) || !CUBE_AUTO_RECOVERY
  AT91C_BASE_WDTC->WDTC_WDMR = AT91C_WDTC_WDDIS;
#endif
  cube_recovery_watchdog_progress();
  HAL_GPIO_Init(); configure_pit(); led_init();
  TRIAL_STAGE(4);
  FLASHD_Initialize(BOARD_MCK);
  cube_recovery_watchdog_progress();
  FLASHD_Lock(AT91C_IFLASH,REC_APP_START,0,0);
  cube_recovery_watchdog_progress();
  FLASHD_Unlock(REC_APP_START,AT91C_IFLASH+AT91C_IFLASH_SIZE,0,0);
  cube_recovery_watchdog_progress();
  TRIAL_STAGE(5);
  int storage_ok;
#ifdef CUBE_AUTO_RECOVERY
  /* A repeatedly hung flash initializer must not create an endless reset
   * storm. Limited Recovery remains reachable; a cold reset retries hardware. */
  storage_ok=(*(volatile uint32_t *)(CUBE_BOOT_GUARD_ADDRESS+4)>3)?0:(flash_init()>=0);
#else
  storage_ok=flash_init()>=0;
#endif
  cube_recovery_watchdog_progress();
#if defined(CUBE_AUTO_RECOVERY) && defined(CUBE_INCIDENT_JOURNAL)
  if(!storage_ok || cube_recovery_boot_prepare(AT91C_BASE_RSTC->RSTC_RSR)) boot_request=1;
#endif
  TRIAL_STAGE(6);
  rec_init();
  cube_recovery_watchdog_progress();
  TRIAL_STAGE(7);
  if(rec_pending()) {
    if(!rec_install()) boot_request=1;
  }
  app_valid=rec_app_valid();
  cube_recovery_watchdog_progress();
  TRIAL_STAGE(8);
#ifdef CUBE_RECOVERY_TRIAL
  TRIAL_STATE[12] = app_valid;
  TRIAL_STATE[13] = *(volatile unsigned int *)0;
  TRIAL_STATE[14] = *(volatile unsigned int *)AT91C_ISRAM;
  TRIAL_STATE[15] = AT91C_BASE_RSTC->RSTC_RSR;
#endif
  if(!boot_request && app_valid) jump_to_application();
  LUN_Init(&lun,0,msd_buffer,0,4096000,512);
  MSDDriver_Initialize(&lun,1); USBD_Connect();
  TRIAL_STAGE(9);
  recovery_network_init(storage_ok);
  cube_recovery_watchdog_progress();
  TRIAL_STAGE(10);
  while(1) {
    MSDDriver_StateMachine();
    recovery_network_task();
    if(rec_received()!=progress){progress=rec_received();activity=timestamp;}
    if(rec_owner() && (uint32_t)(timestamp-activity)>60000){rec_abort(rec_owner());activity=timestamp;}
    if((uint32_t)(timestamp-poll)>=100){
      poll=timestamp;
      if(rec_pending()) {
        if(!pending_since)pending_since=timestamp;
        if((uint32_t)(timestamp-pending_since)>2000){
          /* Allow the HTTP response and USB write acknowledgement to leave. */
          USBD_Disconnect();
          if(rec_install()) {
            *(volatile unsigned char *)AT91C_ISRAM=0;
            AT91C_BASE_RSTC->RSTC_RCR=AT91C_RSTC_PROCRST|AT91C_RSTC_PERRST|AT91C_RSTC_EXTRST|(0xa5u<<24);
            while(1);
          }
          pending_since=timestamp;USBD_Connect();
        }
      } else pending_since=0;
    }
    if((uint32_t)(timestamp-blink)>=125){blink=timestamp;LED_TOGGLE();}
    cube_recovery_watchdog_progress();
  }
}
