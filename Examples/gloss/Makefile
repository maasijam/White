# Project Name
TARGET = gloss

 #DEBUG = 1
 #LDFLAGS += -u _printf_float
 APP_TYPE = BOOT_SRAM

# Sources
CPP_SOURCES = gloss.cpp  ../../daisy_white.cpp

# Library Locations
LIBDAISY_DIR = ../../libdaisy
#STMLIB_DIR = ../../stmlib
DAISYSP_DIR = ../../DaisySP

# Core location, and generic makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

OPT=-O3


include $(SYSTEM_FILES_DIR)/Makefile

