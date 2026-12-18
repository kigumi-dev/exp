srcs-y += ta_shim.c runtime.c
global-incdirs-y += .
KG_ARCHIVE_DIR ?= $(CURDIR)
libnames += kg
libdirs += $(KG_ARCHIVE_DIR)
libdeps += $(KG_ARCHIVE_DIR)/libkg.a
