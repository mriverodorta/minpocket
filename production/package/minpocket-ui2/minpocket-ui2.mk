################################################################################
#
# minpocket-ui2: libminpocket-ui.so.2 from the minpocketui source tree. production/build.sh mounts the tree read-only
# and passes its path in MP1_UI2_SOURCE. The launcher loads the library on first use (native/system-overlay.c).
#
################################################################################

MINPOCKET_UI2_VERSION = 2.0.0-pre.5
MINPOCKET_UI2_SITE = $(MP1_UI2_SOURCE)
MINPOCKET_UI2_SITE_METHOD = local
MINPOCKET_UI2_LICENSE = LGPL-2.1-only, Zlib (Clay), CC0-1.0 (Monogram), MIT (Pixelarticons)
MINPOCKET_UI2_LICENSE_FILES = LICENSE
MINPOCKET_UI2_INSTALL_STAGING = YES
MINPOCKET_UI2_CONF_OPTS = -Dsdl=disabled -Dexamples=false -Dtests=false

$(eval $(meson-package))
