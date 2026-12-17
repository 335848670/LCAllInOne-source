TARGET := iphone:clang:latest:15.0
ARCHS = arm64

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = LCSimpleGrid
LCSimpleGrid_FILES = LCSimpleGrid.m
LCSimpleGrid_CFLAGS = -fobjc-arc
LCSimpleGrid_FRAMEWORKS = UIKit Foundation

include $(THEOS_MAKE_PATH)/tweak.mk
