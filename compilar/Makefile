# Compila emisor.exe: BTstack (puerto Windows/WinUSB) + chip Realtek + fdk-aac + captura WASAPI.
BTSTACK_ROOT := ../terceros/btstack
FDK := ../terceros/fdk-aac/cpp
include $(BTSTACK_ROOT)/example/Makefile.inc

VPATH += ../src $(BTSTACK_ROOT)/platform/windows $(BTSTACK_ROOT)/platform/posix \
         $(BTSTACK_ROOT)/platform/embedded $(BTSTACK_ROOT)/chipset/realtek $(BTSTACK_ROOT)/3rd-party/rijndael \
         $(BTSTACK_ROOT)/3rd-party/bluedroid/encoder/srce $(BTSTACK_ROOT)/3rd-party/bluedroid/decoder/srce

CFLAGS := -I../src $(CFLAGS) -O2 -g -Wall -Wno-unused-function \
          -I$(BTSTACK_ROOT)/platform/windows -I$(BTSTACK_ROOT)/platform/posix \
          -I$(BTSTACK_ROOT)/platform/embedded -I$(BTSTACK_ROOT)/chipset/realtek \
          -I$(BTSTACK_ROOT)/3rd-party/rijndael -I$(BTSTACK_ROOT)/3rd-party/tinydir \
          -I$(BTSTACK_ROOT)/3rd-party/bluedroid/encoder/include -I$(BTSTACK_ROOT)/3rd-party/bluedroid/decoder/include \
          -I$(FDK)/libAACenc/include -I$(FDK)/libSYS/include

FUENTES := $(CORE) $(filter-out sm.c btstack_crypto.c uECC.c,$(COMMON)) sdp_util.c sdp_server.c sdp_client.c device_id_server.c \
           $(AVDTP) btstack_link_key_db_tlv.c \
           btstack_run_loop_windows.c btstack_stdin_windows.c btstack_tlv_windows.c hci_dump_windows_fs.c \
           hci_transport_h2_winusb.c btstack_chipset_realtek.c \
           $(SBC_ENCODER) btstack_sbc_encoder_bluedroid.c btstack_sbc_bluedroid.c $(SBC_DECODER) btstack_sbc_plc.c \
           emisor.c captura.c
OBJ := $(addprefix obj/,$(notdir $(FUENTES:.c=.o)))

SALIDA ?= emisor.exe

$(SALIDA): $(OBJ) libfdk-aac.a
	g++ -o $@ $(OBJ) libfdk-aac.a -static -lsetupapi -lwinusb -lole32 -luuid -lm

obj/%.o: %.c
	@mkdir -p obj
	gcc $(CFLAGS) -c $< -o $@

libfdk-aac.a:
	$(MAKE) -f fdk.mk
