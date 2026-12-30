MODULE_NAME = usb-keyboard
C_CODE = main.c
ASM_CODE =
CLEAN =
ALL_TARGETS =

LDOPTS = $(STAGING)/lib/libusb.a $(STAGING)/lib/libdevmgr.a $(STAGING)/lib/libcon.a
ALL_OBJS = $(STAGING)/lib/libusb.a $(STAGING)/lib/libdevmgr.a $(STAGING)/lib/libcon.a

include $(BUILD_HELPERS)/Makefile.user
