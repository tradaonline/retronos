################################################################################
#
# mali-tg5050: Mali-G57 MC1 GBM/EGL/GLES2 + kmods + trimui_inputd for TG5050
#
################################################################################

MALI_TG5050_VERSION = 0.32.0
MALI_TG5050_SITE = /tg5050-blobs
MALI_TG5050_SITE_METHOD = local
MALI_TG5050_PLASTRON_INPUTS = $(wildcard /tg5050-kmods/*.ko)
MALI_TG5050_LICENSE = PROPRIETARY
MALI_TG5050_REDISTRIBUTE = NO
MALI_TG5050_INSTALL_STAGING = YES
MALI_TG5050_DEPENDENCIES = libdrm
MALI_TG5050_PROVIDES = libegl libgles libgbm

define MALI_TG5050_INSTALL_LIBS
	$(INSTALL) -D -m 0755 $(@D)/lib64/libmali.so.0.32.0 $(1)/usr/lib/libmali.so.0.32.0
	ln -sf libmali.so.0.32.0 $(1)/usr/lib/libmali.so.1
	ln -sf libmali.so.0.32.0 $(1)/usr/lib/libmali.so.0
	ln -sf libmali.so.0.32.0 $(1)/usr/lib/libmali.so
	$(INSTALL) -D -m 0755 $(@D)/lib64/libEGL.so.1.4.0 $(1)/usr/lib/libEGL.so.1.4.0
	ln -sf libEGL.so.1.4.0 $(1)/usr/lib/libEGL.so.1
	ln -sf libEGL.so.1.4.0 $(1)/usr/lib/libEGL.so
	$(INSTALL) -D -m 0755 $(@D)/lib64/libGLESv2.so.2.1.0 $(1)/usr/lib/libGLESv2.so.2.1.0
	ln -sf libGLESv2.so.2.1.0 $(1)/usr/lib/libGLESv2.so.2
	ln -sf libGLESv2.so.2.1.0 $(1)/usr/lib/libGLESv2.so
	$(INSTALL) -D -m 0755 $(@D)/lib64/libGLESv1_CM.so.1.1.0 $(1)/usr/lib/libGLESv1_CM.so.1.1.0
	ln -sf libGLESv1_CM.so.1.1.0 $(1)/usr/lib/libGLESv1_CM.so.1
	ln -sf libGLESv1_CM.so.1.1.0 $(1)/usr/lib/libGLESv1_CM.so
	$(INSTALL) -D -m 0755 $(@D)/lib64/libgbm.so.1.0.0 $(1)/usr/lib/libgbm.so.1.0.0
	ln -sf libgbm.so.1.0.0 $(1)/usr/lib/libgbm.so.1
	ln -sf libgbm.so.1.0.0 $(1)/usr/lib/libgbm.so
endef

define MALI_TG5050_INSTALL_STAGING_CMDS
	$(call MALI_TG5050_INSTALL_LIBS,$(STAGING_DIR))
	mkdir -p $(STAGING_DIR)/usr/include
	cp -a $(@D)/include/EGL $(@D)/include/GLES2 $(@D)/include/GLES3 \
		$(@D)/include/KHR $(@D)/include/gbm.h $(STAGING_DIR)/usr/include/
	$(INSTALL) -D -m 0644 $(MALI_TG5050_PKGDIR)/egl.pc $(STAGING_DIR)/usr/lib/pkgconfig/egl.pc
	$(INSTALL) -D -m 0644 $(MALI_TG5050_PKGDIR)/glesv2.pc $(STAGING_DIR)/usr/lib/pkgconfig/glesv2.pc
	$(INSTALL) -D -m 0644 $(MALI_TG5050_PKGDIR)/gbm.pc $(STAGING_DIR)/usr/lib/pkgconfig/gbm.pc
endef

define MALI_TG5050_INSTALL_TARGET_CMDS
	$(call MALI_TG5050_INSTALL_LIBS,$(TARGET_DIR))
	rm -rf $(TARGET_DIR)/lib/modules/5.15.147 \
		$(TARGET_DIR)/lib/modules/5.15.147-stock \
		$(TARGET_DIR)/lib/modules/5.15.147-retronos
	mkdir -p $(TARGET_DIR)/lib/firmware
	if [ -d /tg5050-kmods ]; then \
		mkdir -p $(TARGET_DIR)/lib/modules/5.15.147-stock $(TARGET_DIR)/lib/modules/5.15.147-retronos; \
		cp -a $(@D)/modules/5.15.147/*.ko $(TARGET_DIR)/lib/modules/5.15.147-stock/; \
		cp -a /tg5050-kmods/*.ko $(TARGET_DIR)/lib/modules/5.15.147-retronos/; \
		ln -sfn /run/kmods $(TARGET_DIR)/lib/modules/5.15.147; \
	else \
		mkdir -p $(TARGET_DIR)/lib/modules/5.15.147; \
		cp -a $(@D)/modules/5.15.147/*.ko $(TARGET_DIR)/lib/modules/5.15.147/; \
	fi
	cp -a $(@D)/firmware/* $(TARGET_DIR)/lib/firmware/
	$(INSTALL) -D -m 0755 $(@D)/bin/trimui_inputd $(TARGET_DIR)/usr/bin/trimui_inputd
	$(INSTALL) -D -m 0755 $(@D)/bin/aic_hciattach $(TARGET_DIR)/usr/bin/aic_hciattach
endef

$(eval $(generic-package))
