# Makefile for hugepage_migrate kernel module
#
# Build:
#   make
#   make KDIR=/path/to/your/kernel/source   (cross-build / custom kernel)
#
# Clean:
#   make clean
#
# Install (optional):
#   sudo make install

# Default: use the running kernel's build directory
KDIR ?= /lib/modules/$(shell uname -r)/build

# Module object
obj-m := hugepage_migrate.o

# Extra CFLAGS (optional: add -DDEBUG for extra pr_debug output)
# ccflags-y += -DDEBUG

# ------------------------------------------------------------------ #
# Standard kernel module targets                                       #
# ------------------------------------------------------------------ #

.PHONY: all clean install uninstall help

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

# Install the module into the running kernel's extra module path
install: all
	$(MAKE) -C $(KDIR) M=$(PWD) modules_install
	depmod -a
	@echo "Module installed. Load with: sudo modprobe hugepage_migrate"

uninstall:
	rm -f /lib/modules/$(shell uname -r)/extra/hugepage_migrate.ko
	depmod -a

# ------------------------------------------------------------------ #
# Convenience load / unload targets (for development)                  #
# ------------------------------------------------------------------ #

.PHONY: load unload reload

load: all
	sudo insmod hugepage_migrate.ko
	@echo "Loaded. sysfs: /sys/kernel/hugepage_migrate/"

unload:
	sudo rmmod hugepage_migrate || true

reload: unload load

# ------------------------------------------------------------------ #
# Quick smoke-test: set phys_addr + target_node, trigger migration     #
# Adjust PHYS_ADDR and TARGET_NODE as needed.                          #
# ------------------------------------------------------------------ #

PHYS_ADDR   ?= 0x200000000
TARGET_NODE ?= 1

SYSFS_DIR = /sys/kernel/hugepage_migrate

.PHONY: test

test:
	@echo "--- Writing phys_addr = $(PHYS_ADDR) ---"
	echo $(PHYS_ADDR) | sudo tee $(SYSFS_DIR)/phys_addr
	@echo "--- Writing target_node = $(TARGET_NODE) ---"
	echo $(TARGET_NODE) | sudo tee $(SYSFS_DIR)/target_node
	@echo "--- Triggering migration ---"
	echo 1 | sudo tee $(SYSFS_DIR)/migrate
	@echo "--- Result ---"
	cat $(SYSFS_DIR)/result

help:
	@echo "Targets:"
	@echo "  all         - build the kernel module (default)"
	@echo "  clean       - remove build artifacts"
	@echo "  install     - install module + run depmod"
	@echo "  uninstall   - remove installed module"
	@echo "  load        - insmod the module"
	@echo "  unload      - rmmod the module"
	@echo "  reload      - rmmod + insmod"
	@echo "  test        - smoke-test via sysfs (set PHYS_ADDR / TARGET_NODE)"
	@echo ""
	@echo "Variables:"
	@echo "  KDIR        = $(KDIR)"
	@echo "  PHYS_ADDR   = $(PHYS_ADDR)"
	@echo "  TARGET_NODE = $(TARGET_NODE)"
