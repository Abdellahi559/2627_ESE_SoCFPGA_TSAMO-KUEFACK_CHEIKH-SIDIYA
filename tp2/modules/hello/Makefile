obj-m := hello.o led_hps.o led_timer.o led_proc.o

KERNEL_SOURCE := $(HOME)/emb/linux-socfpga
CFLAGS_MODULE = -fno-pic

all:
	$(MAKE) -C $(KERNEL_SOURCE) ARCH=arm CROSS_COMPILE=$(CROSS_COMPILE) M=$(shell pwd) CFLAGS_MODULE=$(CFLAGS_MODULE) modules

clean:
	$(MAKE) -C $(KERNEL_SOURCE) ARCH=arm M=$(shell pwd) clean
