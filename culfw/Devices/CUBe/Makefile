###############################################################
#####
##### Makefile for boop - OpenSource firmware for Betty
##### Created at 30.8.2007 02:26 am 
#####
##### boop V0.1 by netguy - ck@mamalala.net
##### Makefile V0.1 by alterego - alteregon@gmx.net
##### Makefile v0.2 by Tobias - tobias-betty@23.gs
#####
###############################################################

###############################################################
#####
##### PATHS (default installation)
#####
##### You can put your path-config into Makefile.local
##### to override these defaults
#####
###############################################################

#ARMBASE = G:/Tools/GNU_Tools_ARM_Embedded/4.8

INCLUDEPATH = $(ARMBASE)/arm-none-eabi/include
LIBPATH = $(ARMBASE)/arm-none-eabi/lib
#ARMPATH = $(ARMBASE)/bin
TOOLPREFIX = arm-none-eabi-
OPENOCDPATH = F:\Tools\OpenOCD
OPENOCD = $(OPENOCDPATH)\openocd.exe -f $(OPENOCDPATH)\target\sam7x256.cfg -f $(OPENOCDPATH)\interface\uniprog.cfg

GENDEPFLAGS = -MMD -MP -MF .dep/$(@F).d

###############################################################
#####
##### Compiler, Linker and Tools
#####
###############################################################

CC = $(ARMPATH)$(TOOLPREFIX)gcc
AS = $(ARMPATH)$(TOOLPREFIX)gcc
LD = $(ARMPATH)$(TOOLPREFIX)gcc
OC = $(ARMPATH)$(TOOLPREFIX)objcopy
OD = $(ARMPATH)$(TOOLPREFIX)objdump
SIZE = $(ARMPATH)$(TOOLPREFIX)size

DEVICE_ID := AT91SAM7X256
CPUFLAGS = -mcpu=arm7tdmi-s
OPTFLAGS = -Os -fno-isolate-erroneous-paths-dereference
DEBUGFLAGS = -DTRACE_LEVEL=4 -DDBGU_UNIT_IN
CFLAGS = -Wall -Wno-strict-aliasing -Wno-unused-but-set-variable -mlong-calls -ffunction-sections -std=c99 -Dflash -D$(OUTPUT) -D$(DEVICE_ID) $(DEBUGFLAGS) -g $(GENDEPFLAGS)
PYTHON ?= python3
CFLAGS += -include .build-version.h
ifneq ($(RECOVERY_BUILD),)
CFLAGS += -DBUILD_NUMBER=\"$(RECOVERY_BUILD)\"
endif

NO_CREDITS ?= 1
ifeq ($(NO_CREDITS),1)
CFLAGS += -DNO_CREDITS
endif

include ../modern-gcc.mk

INC = -I. -I../.. -I../../at91lib -I../../at91lib/usb -I../../clib -I../../at91lib/avr -I../../avr-uip/uip -I../../avr-uip -I$(INCLUDEPATH)
ASFLAGS = -g $(OPTFLAGS) -I. -I../../at91lib -D__ASSEMBLY__ -Dflash
ifneq ($(origin DIAGNOSTICS),undefined)
ifneq ($(origin RADIO_DIAGNOSTICS),undefined)
ifneq ($(DIAGNOSTICS),$(RADIO_DIAGNOSTICS))
$(error Conflicting DIAGNOSTICS and RADIO_DIAGNOSTICS options)
endif
endif
endif
RADIO_DIAGNOSTICS ?= 0
DIAGNOSTICS ?= $(RADIO_DIAGNOSTICS)
ifneq ($(words $(DIAGNOSTICS)),1)
$(error DIAGNOSTICS must be0 or1)
endif
ifneq ($(filter $(DIAGNOSTICS),0 1),$(DIAGNOSTICS))
$(error DIAGNOSTICS must be0 or1)
endif
ifeq ($(DIAGNOSTICS),1)
CFLAGS += -DCUBE_DIAGNOSTICS=1
ASFLAGS += -DCUBE_DIAGNOSTICS=1 -I../../clib
endif
LDFLAGS = -g -nostartfiles -Wl,--gc-sections -T"$(LINK)_flash.lds"  -Xlinker -Map=$(OUTPUT).map
ifeq ($(DIAGNOSTICS),1)
LDFLAGS += -Wl,--defsym,CUBE_DIAGNOSTICS=1
endif
AUTO_RECOVERY ?= 0
INCIDENT_PAGE ?= 0xffffffff
RECOVERY_STAGE_PAGE ?= 0xffffffff
ifeq ($(AUTO_RECOVERY),1)
CFLAGS += -DCUBE_AUTO_RECOVERY=1
ASFLAGS += -DCUBE_AUTO_RECOVERY=1
ifeq ($(DIAGNOSTICS),1)
ifeq ($(INCIDENT_PAGE),0xffffffff)
$(error Diagnostic recovery requires an explicitly verified INCIDENT_PAGE)
endif
ifeq ($(RECOVERY_STAGE_PAGE),0xffffffff)
$(error Diagnostic recovery requires the matching RECOVERY_STAGE_PAGE)
endif
CFLAGS += -DCUBE_INCIDENT_JOURNAL -DCUBE_INCIDENT_FIRST_PAGE=$(INCIDENT_PAGE) -DREC_STAGE_FIRST_PAGE=$(RECOVERY_STAGE_PAGE)
LDFLAGS += -Wl,--defsym,CUBE_RETENTION=1
else
LDFLAGS += -Wl,--defsym,CUBE_WATCHDOG_GUARD=1
endif
endif
LIBS = -lc -lm
THUMBFLAGS = -mthumb -mthumb-interwork


COMPILE = $(CC) $(CPUFLAGS) $(CFLAGS) $(OPTFLAGS) $(INC) 

-include Makefile.local

###############################################################
#####
##### output
#####
###############################################################
OUTPUT = CUBE_BL

###############################################################
#####
##### Do it
#####
###############################################################
# Recursive expansion of Makefile rules.
define expand_dir
 # Reset vars for subdir for the case that Make.conf does not exist
 SUBDIRS :=
 SRCS := 
 THUMBSRCS :=
 THUMBSRCSUNOPT :=
 -include $(1)Make.conf
 ALLSRCS += $$(SRCS:%=$(1)%)
 ALLTHUMBSRCS += $$(THUMBSRCS:%=$(1)%)
 ALLTHUMBSRCSUNOPT += $$(THUMBSRCSUNOPT:%=$(1)%)
 DEPS += $(1).deps
 $$(foreach adir,$$(SUBDIRS),$$(eval $$(call expand_dir,$(1)$$(adir)/)))
endef

ALLSRCS := ../../at91lib/board_cstartup.S
ALLTHUMBSRCS :=
ALLTHUMBSRCSUNOPT :=

$(eval $(call expand_dir,))

OBJS := $(patsubst %.S,%.o,$(ALLSRCS:%.c=%.o)) $(ALLTHUMBSRCS:.c=.thumb.o)

# Rebuild C and assembly together when a profile changes, even for direct targets.
BUILD_CONFIG := $(MAKEFILE_LIST)
COMPILE_STAMP = .compile-options
LINK_STAMP = .link-options
.DEFAULT_GOAL := all
.PHONY: FORCE_BUILD_OPTIONS
define record_build_options
	@signature='$(subst ','"'"',$(1))'; old=; \
	if test -f "$@"; then IFS= read -r old < "$@"; fi; \
	if test "$$signature" != "$$old"; then printf '%s\n' "$$signature" > "$@"; fi
endef
FORCE_BUILD_OPTIONS:
$(COMPILE_STAMP): FORCE_BUILD_OPTIONS
	$(call record_build_options,$(COMPILE) $(ASFLAGS) $(THUMBFLAGS) $(BUILD_CONFIG))
$(LINK_STAMP): FORCE_BUILD_OPTIONS
	$(call record_build_options,$(LD) $(OPTFLAGS) $(LIBS) $(LDFLAGS) $(OBJS) $(BUILD_CONFIG))
$(OBJS): $(BUILD_CONFIG) $(COMPILE_STAMP)

.PHONY: FORCE_BUILD_METADATA
.build-version.h: FORCE_BUILD_METADATA ../../scripts/build_metadata.py ../../version.h
	"$(PYTHON)" ../../scripts/build_metadata.py --project-dir ../.. --output-header $@

$(OBJS): .build-version.h

CUBE_BL:
	make OUTPUT=CUBE_BL LINK=CUBE_BL target

CUBEx4_BL:
	make OUTPUT=CUBEx4_BL LINK=CUBE_BL target
	
CUBE:
	make OUTPUT=CUBE LINK=CUBE target

CUBEx4:
	make OUTPUT=CUBEx4 LINK=CUBE target
		
target:	$(OUTPUT).bin
	$(SIZE) $(OUTPUT).elf
	
all: clean-shared-objs
	make clean2
	make CUBE_BL
	make clean3
	make CUBEx4_BL
	make clean3

%.bin: %.elf
	$(OC) -O binary $< $@

%.hex: %.elf
	$(OC) -O ihex $< $@

$(OUTPUT).elf: $(OBJS) $(LINK_STAMP)
	$(LD)  -L$(LIBPATH) $(OPTFLAGS) -o $@ $(OBJS) $(LIBS) $(LDFLAGS)
	$(SIZE) $(OBJS) $(OUTPUT).elf
	
%.o: %.S
	$(CC) $(ASFLAGS) -c -o $@ $<
	
%.o: %.c
	$(COMPILE) -c -o $@ $<

%.thumb.o: %.c
	$(COMPILE) $(THUMBFLAGS) -c -o $@ $<
		
program: $(OUTPUT).bin
	$(OPENOCD) -c init -c 'f_image $<' -c shutdown

programBL: $(OUTPUT).bin
	$(OPENOCD) -c init -c 'f_imageBL $<' -c shutdown

program_bl: $(OUTPUT).bin
	$(OPENOCD) -c init -c 'f_image2 $<' -c shutdown
			
clean:
	-rm -Rf obj/*
	-rm -Rf .dep/*
	-rm -Rf .dep
	-rm -f $(OBJS) *.elf *.bin *.hex *.map *~ ../../at91lib/*.o 

clean2:
	-rm -Rf obj/*
	-rm -Rf .dep/*
	-rm -Rf .dep
	-rm -f $(OBJS) $(OUTPUT).elf $(OUTPUT).bin $(OUTPUT).hex $(OUTPUT).map *~

clean3:
	-rm -Rf obj/*
	-rm -Rf .dep/*
	-rm -Rf .dep
	-rm -f $(OBJS) *.elf *.hex *.map *~
		
$(shell mkdir $(OBJDIR) 2>/dev/null)

-include $(shell mkdir .dep 2>/dev/null) $(wildcard .dep/*)
