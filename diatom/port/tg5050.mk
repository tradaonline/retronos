# Diatom's TG5050 port (port/tg5050.c): same KMSDRM/GBM/EGL/GLES2 libs as pixel2,
# plus -lmali (libgbm/libEGL/libGLESv2 are thin stubs forwarding to libmali.so.0).
include port/pixel2.mk
LDFLAGS += -lmali
