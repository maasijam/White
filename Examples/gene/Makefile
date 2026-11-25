# Project Name
TARGET = gene

 #DEBUG = 1
 #LDFLAGS += -u _printf_float
APP_TYPE = BOOT_QSPI

# Sources
CPP_SOURCES = gene.cpp  ../../daisy_white.cpp

# FatFS middleware (microSD / options.txt)
USE_FATFS = 1

# Library Locations
LIBDAISY_DIR = ../../libdaisy
#STMLIB_DIR = ../../stmlib
DAISYSP_DIR = ../../DaisySP

# Core location, and generic makefile.
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

#OPT=-O3


include $(SYSTEM_FILES_DIR)/Makefile