# Project Name
TARGET = grainwaves

 #DEBUG = 1
 #LDFLAGS += -u _printf_float
 #APP_TYPE = BOOT_NONE
 USE_FATFS = 1

#APP_TYPE = BOOT_SRAM

# Sources
CPP_SOURCES = grainwaves.cpp sample.cpp ../../daisy_white.cpp

# Library Locations
LIBDAISY_DIR = ../../libdaisy
DAISYSP_DIR = ../../DaisySP

# Core location, and generic makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
