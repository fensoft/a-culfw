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

TARGETSTART = 0x110000
-include recovery_local.mk
STAGE_PAGE ?= 0xffffffff
TRIAL ?= 0
ifeq ($(TRIAL),1)
BUILDDIR = build/stage-$(STAGE_PAGE)/trial
else
BUILDDIR = build/stage-$(STAGE_PAGE)/prod
endif
OBJDIR = $(BUILDDIR)/obj/a/b/c/
IMAGE = $(BUILDDIR)/bootloader_CUBE

###############################################################
#####
##### PATHS (default installation)
#####
##### You can put your path-config into Makefile.local
##### to override these defaults
#####
###############################################################

#ARMBASE = F:/Tools/GNU_Tools_ARM_Embedded/4.8

INCLUDEPATH = $(ARMBASE)/arm-none-eabi/include
LIBPATH = $(ARMBASE)/arm-none-eabi/lib
#ARMPATH = $(ARMBASE)/bin
TOOLPREFIX = arm-none-eabi-
OPENOCDPATH = F:\Tools\OpenOCD
OPENOCD = $(OPENOCDPATH)\openocd.exe -f $(OPENOCDPATH)\target\sam7x256.cfg -f $(OPENOCDPATH)\interface\uniprog.cfg

GENDEPFLAGS = -MMD -MP -MF $@.d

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

#-DDBGU_UNIT_IN
CPUFLAGS = -mcpu=arm7tdmi-s
OPTFLAGS = -Os -fno-isolate-erroneous-paths-dereference
CFLAGS = -Wall -mlong-calls -ffunction-sections -std=c99 -Dflash -DTRACE_LEVEL=0 -D$(OUTPUT) -DCUBE_RECOVERY -fcommon -g $(GENDEPFLAGS)
CFLAGS += -DTARGETSTART=$(TARGETSTART)
CFLAGS += -DREC_STAGE_FIRST_PAGE=$(STAGE_PAGE)
INC = -I. -I../ -I../../../at91lib -I../../../clib -I../../../at91lib/usb -I../../../avr-uip -I../../../avr-uip/uip -I$(INCLUDEPATH)
ASFLAGS = -g $(OPTFLAGS) -I. -I../ -I../../../at91lib -D__ASSEMBLY__ -Dflash -Dbootloader_CUBE -DCUBE_RECOVERY
ifeq ($(TRIAL),1)
CFLAGS += -DCUBE_RECOVERY_TRIAL
ASFLAGS += -DCUBE_RECOVERY_TRIAL
endif
LDFLAGS = -g -nostartfiles -Wl,--gc-sections -T"$(OUTPUT)_flash.lds"  -Xlinker -Map=$(IMAGE).map
AUTO_RECOVERY ?= 0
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
INCIDENT_PAGE ?= 0xffffffff
ifeq ($(DIAGNOSTICS),1)
CFLAGS += -DCUBE_DIAGNOSTICS=1
ASFLAGS += -DCUBE_DIAGNOSTICS=1
endif
ifeq ($(AUTO_RECOVERY),1)
CFLAGS += -DCUBE_AUTO_RECOVERY=1
ASFLAGS += -DCUBE_AUTO_RECOVERY=1
ifeq ($(DIAGNOSTICS),1)
ifeq ($(INCIDENT_PAGE),0xffffffff)
$(error Diagnostic recovery requires an explicitly verified INCIDENT_PAGE)
endif
CFLAGS += -DCUBE_INCIDENT_JOURNAL -DCUBE_INCIDENT_FIRST_PAGE=$(INCIDENT_PAGE)
LDFLAGS += -Wl,--defsym,CUBE_RETENTION=1
else
LDFLAGS += -Wl,--defsym,CUBE_WATCHDOG_GUARD=1
endif
endif
LIBS = -Wl,--start-group -lc -lm -lgcc -lnosys -Wl,--end-group
THUMBFLAGS = -mthumb -mthumb-interwork

COMPILE = $(CC) $(CPUFLAGS) $(CFLAGS) $(OPTFLAGS) $(INC)

-include Makefile.local

###############################################################
#####
##### output
#####
###############################################################
OUTPUT = bootloader_CUBE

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
 -include $(1)Make.conf
 ALLSRCS += $$(SRCS:%=$(1)%)
 ALLTHUMBSRCS += $$(THUMBSRCS:%=$(1)%)
 $$(foreach adir,$$(SUBDIRS),$$(eval $$(call expand_dir,$(1)$$(adir)/)))
endef

ALLSRCS := board_cstartup.S
ALLTHUMBSRCS :=

$(eval $(call expand_dir,))

OBJS := $(addprefix $(OBJDIR),$(patsubst %.S,%.o,$(ALLSRCS:%.c=%.o)) $(ALLTHUMBSRCS:.c=.thumb.o))

# Capture configuration before the generated compiler dependencies are included.
BUILD_CONFIG := $(MAKEFILE_LIST)
COMPILE_STAMP = $(BUILDDIR)/compile.command
LINK_STAMP = $(BUILDDIR)/link.command
.DEFAULT_GOAL := all
.PHONY: all program programBL clean clean2 clean3 FORCE

# Keep timestamps stable when the effective command is unchanged. This catches
# command-line flag overrides too, without rebuilding every incremental make.
define record_command
	@mkdir -p $(dir $@)
	@signature='$(subst ','"'"',$(1))'; old=; \
	if test -f "$@"; then IFS= read -r old < "$@"; fi; \
	if test "$$signature" != "$$old"; then printf '%s\n' "$$signature" > "$@"; fi
endef

FORCE:

$(COMPILE_STAMP): FORCE
	$(call record_command,$(COMPILE) $(ASFLAGS) $(THUMBFLAGS) $(BUILD_CONFIG))

$(LINK_STAMP): FORCE
	$(call record_command,$(LD) -L$(LIBPATH) $(OPTFLAGS) $(LIBS) $(LDFLAGS) $(OBJS) $(BUILD_CONFIG))

$(OBJS): $(BUILD_CONFIG) $(COMPILE_STAMP)

all: $(IMAGE).bin
	$(SIZE) $(IMAGE).elf
ifeq ($(TRIAL),0)
	cp $(IMAGE).bin $(OUTPUT).bin
	cp $(IMAGE).bin ../$(OUTPUT).bin
endif

%.bin: %.elf
	$(OC) -O binary $< $@

%.hex: %.elf
	$(OC) -O ihex $< $@

$(IMAGE).elf: $(OBJS) $(OUTPUT)_flash.lds $(BUILD_CONFIG) $(LINK_STAMP)
	$(LD)  -L$(LIBPATH) $(OPTFLAGS) -o $@ $(OBJS) $(LIBS) $(LDFLAGS)
	$(SIZE) $(OBJS) $@

$(OBJDIR)%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c -o $@ $<

$(OBJDIR)%.o: %.c recovery_public_key.h
	@mkdir -p $(dir $@)
	$(COMPILE) -c -o $@ $<

$(OBJDIR)%.thumb.o: %.c recovery_public_key.h
	@mkdir -p $(dir $@)
	$(COMPILE) $(THUMBFLAGS) -c -o $@ $<

recovery_public_key.h:
	@echo "Generate a signing key outside the repository and export its public header here (see RECOVERY.md)"
	@exit 1

programBL: $(IMAGE).bin
	$(OPENOCD) -c init -c 'f_imageBL $(IMAGE).bin' -c shutdown

program: $(IMAGE).bin
	$(OPENOCD) -c init -c 'f_image $(IMAGE).bin' -c shutdown

clean:
	$(RM) -r "$(BUILDDIR)"

# Compatibility aliases; all cleaning is scoped to the selected configuration.
clean2 clean3: clean

-include $(OBJS:.o=.o.d)
