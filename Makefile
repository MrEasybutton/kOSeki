ASM = /usr/bin/nasm
CC = /usr/bin/gcc
LD = /usr/bin/ld
STRIP = /usr/bin/strip
GRUB = /usr/bin/grub-mkrescue

SRC = src
ASM_SRC = $(SRC)/asm
LWIP_DIR = external/lwip/src
MBEDTLS_DIR = external/mbedtls

.DEFAULT_GOAL := all
ARCH ?= i386

BUILD = build
BUILD_DIR = $(BUILD)/$(ARCH)
OBJ = $(BUILD_DIR)/obj

ASM_OBJ = $(OBJ)/asm
APPS_OBJ = $(OBJ)/apps
MISC_OBJ = $(OBJ)/misc
BEEBS_OBJ = $(OBJ)/biboo67
LWIP_OBJ = $(OBJ)/lwip
KRNL_OBJ = $(OBJ)/kernel
MEM_OBJ = $(KRNL_OBJ)/mem
PROC_OBJ = $(KRNL_OBJ)/proc
GRAPHICS_OBJ = $(OBJ)/graphics
DRIVER_OBJ = $(OBJ)/driver
AUDIO_OBJ = $(OBJ)/audio
FS_OBJ = $(KRNL_OBJ)/fs
NET_OBJ = $(OBJ)/net
BAUX2_OBJ = $(OBJ)/baux2
MBEDTLS_OBJ = $(OBJ)/mbedtls
UTILS_OBJ = $(OBJ)/utils

CONFIG = ./config
OUT = $(BUILD_DIR)/out
INC = ./include
INCLUDE = -I$(INC) -Iinclude/net_port -I$(LWIP_DIR)/include -I$(MBEDTLS_DIR)/include -I$(MBEDTLS_DIR)/library

MKDIR= mkdir -p
CP = cp -f
RM = rm -rf
DEFINES = -DMBEDTLS_CONFIG_FILE=\"net_port/mbedtls_config.h\"

QEMU= qemu-system-x86_64
QEMU_FLAGS= -boot d -cdrom $(TARGET_ISO) -drive file=fat32.img,format=raw -audiodev pa,id=snd0 -device pcspk,audiodev=snd0 -serial file:debug.log -vga virtio -full-screen

ifeq ($(ARCH),x86_64)
ASM_FLAGS = -f elf64 -DARCH_X86_64
CC_ARCH_FLAGS = -m64 -mno-red-zone -fno-pic -fno-pie
LD_ARCH_FLAGS = -m elf_x86_64
ARCH_LIBS = $(shell $(CC) $(CC_ARCH_FLAGS) -print-libgcc-file-name)
BIOS32_OBJECTS =
GRUB_CFG = $(CONFIG)/grub_x86_64.cfg
else
ASM_FLAGS = -f elf32
CC_ARCH_FLAGS = -m32
LD_ARCH_FLAGS = -m elf_i386
ARCH_LIBS =
BIOS32_OBJECTS = $(ASM_OBJ)/bios32_call.o $(KRNL_OBJ)/bios32.o
GRUB_CFG = $(CONFIG)/grub.cfg
endif
CC_FLAGS = $(INCLUDE) -I$(SRC) $(DEFINES) $(CC_ARCH_FLAGS) -std=gnu99 -ffreestanding -Wall -Wextra
LD_FLAGS = $(LD_ARCH_FLAGS) -T $(CONFIG)/linker.ld -nostdlib --allow-multiple-definition

TARGET=$(OUT)/kOSeki.bin
TARGET_ISO=$(OUT)/kOSeki.iso
ISO_DIR=$(OUT)/isodir
TARGET_WIN_ISO=$(OUT)/kOSeki-win.iso
WIN_ISO_DIR=$(OUT)/win-isodir

LWIP_SOURCES = $(LWIP_DIR)/core/init.c \
               $(LWIP_DIR)/core/def.c \
               $(LWIP_DIR)/core/dns.c \
               $(LWIP_DIR)/core/inet_chksum.c \
               $(LWIP_DIR)/core/ip.c \
               $(LWIP_DIR)/core/mem.c \
               $(LWIP_DIR)/core/memp.c \
               $(LWIP_DIR)/core/netif.c \
               $(LWIP_DIR)/core/pbuf.c \
               $(LWIP_DIR)/core/raw.c \
               $(LWIP_DIR)/core/stats.c \
               $(LWIP_DIR)/core/sys.c \
               $(LWIP_DIR)/core/tcp.c \
               $(LWIP_DIR)/core/tcp_in.c \
               $(LWIP_DIR)/core/tcp_out.c \
               $(LWIP_DIR)/core/timeouts.c \
               $(LWIP_DIR)/core/udp.c \
               $(LWIP_DIR)/core/ipv4/acd.c \
               $(LWIP_DIR)/core/ipv4/autoip.c \
               $(LWIP_DIR)/core/ipv4/dhcp.c \
               $(LWIP_DIR)/core/ipv4/etharp.c \
               $(LWIP_DIR)/core/ipv4/icmp.c \
               $(LWIP_DIR)/core/ipv4/igmp.c \
               $(LWIP_DIR)/core/ipv4/ip4.c \
               $(LWIP_DIR)/core/ipv4/ip4_addr.c \
               $(LWIP_DIR)/core/ipv4/ip4_frag.c \
               $(LWIP_DIR)/core/altcp.c \
               $(LWIP_DIR)/core/altcp_alloc.c \
               $(LWIP_DIR)/core/altcp_tcp.c \
               $(LWIP_DIR)/apps/altcp_tls/altcp_tls_mbedtls.c \
               $(LWIP_DIR)/apps/altcp_tls/altcp_tls_mbedtls_mem.c \
               $(LWIP_DIR)/apps/mqtt/mqtt.c \
               $(LWIP_DIR)/netif/ethernet.c

MBEDTLS_SOURCES = $(MBEDTLS_DIR)/library/aes.c \
                  $(MBEDTLS_DIR)/library/asn1parse.c \
                  $(MBEDTLS_DIR)/library/asn1write.c \
                  $(MBEDTLS_DIR)/library/bignum.c \
                  $(MBEDTLS_DIR)/library/cipher.c \
                  $(MBEDTLS_DIR)/library/cipher_wrap.c \
                  $(MBEDTLS_DIR)/library/constant_time.c \
                  $(MBEDTLS_DIR)/library/ctr_drbg.c \
                  $(MBEDTLS_DIR)/library/ccm.c \
                  $(MBEDTLS_DIR)/library/chacha20.c \
                  $(MBEDTLS_DIR)/library/poly1305.c \
                  $(MBEDTLS_DIR)/library/chachapoly.c \
                  $(MBEDTLS_DIR)/library/ecdh.c \
                  $(MBEDTLS_DIR)/library/ecdsa.c \
                  $(MBEDTLS_DIR)/library/ecp.c \
                  $(MBEDTLS_DIR)/library/ecp_curves.c \
                  $(MBEDTLS_DIR)/library/entropy.c \
                  $(MBEDTLS_DIR)/library/gcm.c \
                  $(MBEDTLS_DIR)/library/md.c \
                  $(MBEDTLS_DIR)/library/oid.c \
                  $(MBEDTLS_DIR)/library/pk.c \
                  $(MBEDTLS_DIR)/library/pk_wrap.c \
                  $(MBEDTLS_DIR)/library/pkparse.c \
                  $(MBEDTLS_DIR)/library/rsa.c \
                  $(MBEDTLS_DIR)/library/rsa_internal.c \
                  $(MBEDTLS_DIR)/library/sha256.c \
                  $(MBEDTLS_DIR)/library/sha1.c \
                  $(MBEDTLS_DIR)/library/sha512.c \
                  $(MBEDTLS_DIR)/library/ssl_cli.c \
                  $(MBEDTLS_DIR)/library/ssl_msg.c \
                  $(MBEDTLS_DIR)/library/ssl_tls.c \
                  $(MBEDTLS_DIR)/library/ssl_ciphersuites.c \
                  $(MBEDTLS_DIR)/library/x509.c \
                  $(MBEDTLS_DIR)/library/x509_crt.c \
                  $(MBEDTLS_DIR)/library/platform.c \
                  $(MBEDTLS_DIR)/library/platform_util.c

LWIP_OBJS = $(patsubst $(LWIP_DIR)/%.c, $(LWIP_OBJ)/%.o, $(LWIP_SOURCES))
MBEDTLS_OBJS = $(patsubst $(MBEDTLS_DIR)/library/%.c, $(MBEDTLS_OBJ)/%.o, $(MBEDTLS_SOURCES))

OBJECTS=$(ASM_OBJ)/boot.o $(ASM_OBJ)/tables.o $(ASM_OBJ)/interrupts.o $(BIOS32_OBJECTS) \
        $(KRNL_OBJ)/ports.o \
        $(UTILS_OBJ)/string.o $(UTILS_OBJ)/console.o \
        $(KRNL_OBJ)/gdt.o $(KRNL_OBJ)/idt.o $(KRNL_OBJ)/isr.o \
		$(DRIVER_OBJ)/8259_pic.o \
        $(DRIVER_OBJ)/keyboard.o $(DRIVER_OBJ)/bae.o $(PROC_OBJ)/cmdtree.o $(PROC_OBJ)/grem.o $(PROC_OBJ)/registry.o \
    	$(KRNL_OBJ)/kernel.o \
        $(GRAPHICS_OBJ)/graphics.o \
		$(OBJ)/fonts/fuzzy.o $(OBJ)/fonts/kalnia.o $(OBJ)/fonts/fonts.o \
        $(DRIVER_OBJ)/ide.o $(MEM_OBJ)/kheap.o $(MEM_OBJ)/pmm.o \
        $(GRAPHICS_OBJ)/vesa.o $(FS_OBJ)/fat32.o $(GRAPHICS_OBJ)/bmp.o $(UTILS_OBJ)/libgcc.o \
        $(GRAPHICS_OBJ)/gui.o $(GRAPHICS_OBJ)/pon.o $(PROC_OBJ)/cmos.o $(UTILS_OBJ)/serial.o \
		$(KRNL_OBJ)/pci.o \
		$(DRIVER_OBJ)/e1000.o \
		$(NET_OBJ)/net.o \
		$(NET_OBJ)/k_netif.o \
		$(NET_OBJ)/net_mqtt.o \
		$(NET_OBJ)/net_test.o \
		$(PROC_OBJ)/kronii.o \
		$(PROC_OBJ)/procsys.o $(UTILS_OBJ)/utils.o $(UTILS_OBJ)/kmath.o \
		$(NET_OBJ)/mbedtls_port.o \
        $(DRIVER_OBJ)/ac97.o $(AUDIO_OBJ)/synth.o $(AUDIO_OBJ)/mp3.o \
		$(patsubst $(SRC)/apps/%.c,$(APPS_OBJ)/%.o,$(wildcard $(SRC)/apps/*.c)) \
		$(MISC_OBJ)/config.o $(MISC_OBJ)/yeet.o $(MISC_OBJ)/dialogue.o $(MISC_OBJ)/guide.o \
		$(BEEBS_OBJ)/biboo67.o \
		$(UTILS_OBJ)/texture_cache.o \
		$(BAUX2_OBJ)/baux2.o $(BAUX2_OBJ)/scanner.o $(BAUX2_OBJ)/parser.o $(BAUX2_OBJ)/environment.o $(BAUX2_OBJ)/interpreter.o \
		$(LWIP_OBJS) \
		$(MBEDTLS_OBJS)

DEPFLAGS = -MMD -MP -MF $(@:.o=.d) -MT $@
-include $(OBJECTS:.o=.d)

.PHONY: all clean clean-libs distclean libs rootfs run run_win run_64 run_win_64 distclean-all apps apps-clean appsfull src-clean rebuild x86_64

src-clean:
	@printf "[ cleaning OBJs for src... ]\n"
	@if [ -d $(OBJ) ]; then find $(OBJ) -mindepth 1 -maxdepth 1 ! -name lwip ! -name mbedtls ! -name net -exec $(RM) {} +; fi
	$(RM) $(APPS_OBJ)
	@printf "[ done :D ]\n"

apps: $(APPS_OBJ) $(patsubst $(SRC)/apps/%.c, $(APPS_OBJ)/%.o, $(wildcard $(SRC)/apps/*.c))
	@printf "[ linking... ]\n\n"
	@printf "𝓼𝓽𝓲𝓬𝓴𝓲𝓷𝓰 𝓸𝓾𝓽 𝔂𝓸𝓾𝓻 𝓰𝔂𝓪𝓽𝓽 𝓯𝓸𝓻 𝓝𝓮𝓻𝓲𝔃𝔃𝓵𝓮𝓻\n\n"
	$(LD) $(LD_FLAGS) -o $(TARGET) $(OBJECTS) $(ARCH_LIBS)
	@printf "\n[ building ISO... ]\n"
	@printf "𝔂𝓸𝓾'𝓻𝓮 𝓼𝓸 𝓑𝓐𝓤 𝓑𝓐𝓤\n\n"
	$(MKDIR) $(ISO_DIR)/boot/grub
	$(CP) $(TARGET) $(ISO_DIR)/boot/
	$(STRIP) --strip-debug $(ISO_DIR)/boot/kOSeki.bin
	$(CP) $(GRUB_CFG) $(ISO_DIR)/boot/grub/grub.cfg
	$(GRUB) -o $(TARGET_ISO) $(ISO_DIR)
	@printf "\n[ finished rebuilding apps ]\n"

apps-clean:
	@printf "[ cleaning OBJs for apps ]\n"
	$(RM) $(APPS_OBJ)
	@printf "[ done :D ]\n"

appsfull: apps-clean apps

# for fat32.img bundled in the iso (removed to speed up build): $(CP) $(FAT32_IMG) $(ISO_DIR)/boot/

.PHONY: all i386 x86_64

all: i386 x86_64

i386:
	$(MAKE) ARCH=i386 buildall

x86_64:
	$(MAKE) ARCH=x86_64 buildall

buildall: $(OBJECTS) $(OUT)
	@printf "[ linking $(ARCH)... ]\n"
	@printf "𝓼𝓽𝓲𝓬𝓴𝓲𝓷𝓰 𝓸𝓾𝓽 𝔂𝓸𝓾𝓻 𝓰𝔂𝓪𝓽𝓽 𝓯𝓸𝓻 𝓝𝓮𝓻𝓲𝔃𝔃𝓵𝓮𝓻\n\n"
	$(LD) $(LD_FLAGS) -o $(TARGET) $(OBJECTS) $(ARCH_LIBS)

	@printf "[ building ISO for $(ARCH)... ]\n"
	@printf "𝔂𝓸𝓾'𝓻𝓮 𝓼𝓸 𝓑𝓐𝓤 𝓑𝓐𝓤\n\n"
	$(MKDIR) $(ISO_DIR)/boot/grub
	$(CP) $(TARGET) $(ISO_DIR)/boot/
	$(STRIP) --strip-debug $(ISO_DIR)/boot/kOSeki.bin
	$(CP) $(GRUB_CFG) $(ISO_DIR)/boot/grub/grub.cfg
	$(GRUB) -o $(TARGET_ISO) $(ISO_DIR)

	@printf "[ $(ARCH) BUILD COMPLETE ]\n"
	@printf "𝔂𝓸𝓾'𝓻𝓮 𝓼𝓸 𝓫𝓲𝓫𝓸𝓸 𝓽𝓪𝔁 :D\n\n"

$(OBJ)/%.o : $(SRC)/%.c
	@printf "[ $< ]\n"
	@mkdir -p $(dir $@)
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(OBJ)/fonts/%.o : $(SRC)/fonts/%.c | $(OBJ)/fonts
	@printf "[ $< ]\n"
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(APPS_OBJ)/Baetracer.o: CC_FLAGS += -O2
$(GRAPHICS_OBJ)/graphics.o: CC_FLAGS += -O2
$(GRAPHICS_OBJ)/gui.o: CC_FLAGS += -O2
$(GRAPHICS_OBJ)/bmp.o: CC_FLAGS += -O2
$(GRAPHICS_OBJ)/vesa.o: CC_FLAGS += -O2
$(UTILS_OBJ)/string.o: CC_FLAGS += -O2
$(BEEBS_OBJ)/biboo67.o: CC_FLAGS += -O2
$(APPS_OBJ)/DOOM.o: CC_FLAGS += -O2
$(AUDIO_OBJ)/synth.o: CC_FLAGS += -O2

$(APPS_OBJ)/%.o : $(SRC)/apps/%.c | $(APPS_OBJ)
	@printf "[ $< ]\n"
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(LWIP_OBJ)/%.o : $(LWIP_DIR)/%.c | $(LWIP_OBJ)
	@printf "[ $< ]\n"
	@mkdir -p $(dir $@)
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(MBEDTLS_OBJ)/%.o : $(MBEDTLS_DIR)/library/%.c | $(MBEDTLS_OBJ)
	@printf "[ $< ]\n"
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(OBJ)/net/%.o : $(SRC)/net/%.c | $(OBJ)/net
	@printf "[ $< ]\n"
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(OBJ)/baux2/%.o : $(SRC)/baux2/%.c | $(OBJ)/baux2
	@printf "[ $< ]\n"
	$(CC) $(CC_FLAGS) $(DEPFLAGS) -c $< -o $@
	@printf "\n"

$(ASM_OBJ)/%.o : $(ASM_SRC)/%.asm | $(ASM_OBJ)
	@printf "[ $< ]\n"
	$(ASM) $(ASM_FLAGS) $< -o $@
	@printf "\n"

$(OBJ)/fonts:
	$(MKDIR) $(OBJ)/fonts

$(APPS_OBJ):
	$(MKDIR) $(APPS_OBJ)

$(LWIP_OBJ):
	$(MKDIR) $(LWIP_OBJ)

$(MBEDTLS_OBJ):
	$(MKDIR) $(MBEDTLS_OBJ)

$(OBJ)/net:
	$(MKDIR) $(OBJ)/net

$(OBJ)/baux2:
	$(MKDIR) $(OBJ)/baux2

$(OBJ):
	$(MKDIR) $(OBJ)

$(ASM_OBJ):
	$(MKDIR) $(ASM_OBJ)

$(OUT):
	@$(MKDIR) $(OUT)

FAT32_IMG = fat32.img
FAT32_SIZE_MB = 64
ROOTFS = rootfs
MOUNT_POINT = /mnt/fat32

VBOXMANAGE = "/mnt/c/Program Files/Oracle/VirtualBox/VBoxManage.exe"

rootfs:
	@printf "[ reformatting image... ]\n"
	@if mountpoint -q $(MOUNT_POINT); then sudo umount $(MOUNT_POINT); fi
	dd if=/dev/zero of=$(FAT32_IMG) bs=1M count=$(FAT32_SIZE_MB)
	mkfs.fat -F 32 -s 8 $(FAT32_IMG)
	@printf "[ mounting... (zamn) ]\n"
	sudo mkdir -p $(MOUNT_POINT)
	sudo mount -o loop $(FAT32_IMG) $(MOUNT_POINT)
	sudo cp -r $(ROOTFS)/. $(MOUNT_POINT)/
	sudo umount $(MOUNT_POINT)
	@printf "[ done :D ]\n"

vdi:
	@printf "[ CONVERTING UR IMAGE TO VDI (use in VBox) ]\n"
	$(RM) fat32.vdi
	$(VBOXMANAGE) convertfromraw $(FAT32_IMG) fat32.vdi --format VDI
	
	@printf ">> created fat32.vdi successfully! >>\n"

clean:
	@printf "[ cleaning all build artifacts (external libs preserved)... ]\n"
	@for arch in i386 x86_64; do \
		rm -rf build/$$arch/out; \
		if [ -d build/$$arch/obj ]; then \
			find build/$$arch/obj -mindepth 1 -maxdepth 1 \
				! -name lwip ! -name mbedtls \
				-exec rm -rf {} +; \
		fi; \
	done
	@printf "[ done :D ]\n"

clean-libs:
	@printf "[ cleaning external libs... ]\n"
	$(RM) $(LWIP_OBJ) $(MBEDTLS_OBJ)
	@printf "[ done :D ]\n"

distclean: rootfs
	@printf "[ cleaning all artifacts... ]\n"
	$(RM) $(OUT) $(OBJ)
	@printf "[ done :D ]\n"

distclean-all: rootfs
	$(RM) $(BUILD)

libs: $(LWIP_OBJS) $(MBEDTLS_OBJS)
	@printf "[ built external libs!! ]\n"

rebuild: clean all

X64_ISO = $(BUILD)/x86_64/out/kOSeki.iso

# -display gtk,zoom-to-fit=on
# do -accel kvm -cpu host for slow startup, high performance

#-accel kvm -cpu host
run:
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘\n\n"
	qemu-system-x86_64 \
		-machine pc,vmport=on \
		-vga std \
		-boot d \
		-cdrom $(TARGET_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-netdev user,id=u1,hostfwd=udp::1234-:1234 \
		-device e1000,netdev=u1

run_64: x86_64
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘\n\n"
	qemu-system-x86_64 \
		-machine pc,vmport=on \
		-vga std \
		-boot d \
		-cdrom $(X64_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-netdev user,id=u1,hostfwd=udp::1234-:1234 \
		-device e1000,netdev=u1

# sound doesnt work in WSL cause audio forwarding issue, this is just for directSound

$(TARGET_WIN_ISO): all $(CONFIG)/grub_win.cfg
	$(MKDIR) $(WIN_ISO_DIR)/boot/grub
	$(CP) $(TARGET) $(WIN_ISO_DIR)/boot/
	$(STRIP) --strip-debug $(WIN_ISO_DIR)/boot/kOSeki.bin
	$(CP) $(CONFIG)/grub_win.cfg $(WIN_ISO_DIR)/boot/grub/grub.cfg
	$(GRUB) -o $(TARGET_WIN_ISO) $(WIN_ISO_DIR)

run_win: $(TARGET_WIN_ISO)
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘 (sing it with me! :D)\n\n"
	"/mnt/c/Program Files/qemu/qemu-system-x86_64.exe" \
		-accel whpx,kernel-irqchip=off \
		-boot d \
		-cdrom $(TARGET_WIN_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-audiodev dsound,id=snd0 \
		-device AC97,audiodev=snd0

run_win_64: x86_64
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘 (sing it with me! :D)\n\n"
	"/mnt/c/Program Files/qemu/qemu-system-x86_64.exe" \
		-accel whpx,kernel-irqchip=off \
		-boot d \
		-cdrom $(X64_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-audiodev dsound,id=snd0 \
		-device AC97,audiodev=snd0

# for sound while the hardware-accel is still slow to startup :p
run_win_legacy:
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘 (sing it with me! :D)\n\n"
	"/mnt/c/Program Files/qemu/qemu-system-x86_64.exe" \
		-boot d \
		-cdrom $(TARGET_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-audiodev dsound,id=snd0 \
		-device AC97,audiodev=snd0 \

dev: i386 run
dev64: x86_64 run_win_64

# check serial.log for debug log output!!

debug:
	qemu-system-x86_64 \
		-boot d \
		-cdrom $(TARGET_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-netdev user,id=u1,hostfwd=udp::1234-:1234 \
		-device e1000,netdev=u1 \
		-serial file:serial.log \

run_win_debug:
	@printf "𝓲 𝓳𝓾𝓼𝓽 𝔀𝓪𝓷𝓷𝓪 𝓫𝓮 𝔂𝓸𝓾𝓻 𝓢𝓗𝓘𝓞𝓡𝓘 (sing it with me! :D)\n\n"
	"/mnt/c/Program Files/qemu/qemu-system-x86_64.exe" \
		-accel whpx,kernel-irqchip=off \
		-boot d \
		-cdrom $(TARGET_ISO) \
		-drive file=fat32.img,format=raw \
		-m 64 \
		-audiodev dsound,id=snd0 \
		-device AC97,audiodev=snd0 \
		-serial file:serial.log \