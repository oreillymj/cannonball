# -----------------------------------------------------------------------------
# CannonBall Linux Setup, OpenGL ES 2.0 renderer
#
# For ARM boards such as the Raspberry Pi 4 and 5, whose GPUs are built for
# OpenGL ES. Uses the same renderer as the Android build (sdl2/rendergles.cpp),
# through EGL, so it also runs from the console without a desktop (SDL's KMS/DRM
# video driver). linux-setup.sh picks this file on ARM, or with --gles.
# -----------------------------------------------------------------------------

# Use OpenGL ES for rendering.
set(OPENGLES 1)

find_library(GLESV2_LIBRARY NAMES GLESv2)
if(NOT GLESV2_LIBRARY)
    message(FATAL_ERROR "libGLESv2 not found. Install the OpenGL ES development files "
                        "(Debian / Raspberry Pi OS: libgles-dev).")
endif()

# Platform Specific Libraries
set(platform_link_libs
    ${GLESV2_LIBRARY}
)
