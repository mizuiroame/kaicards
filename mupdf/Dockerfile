# MuPDF for Switch 2 under the AGPL-3.0 (as in KaiReader, with one patch below):
# KaiCards draws cards' HTML and CSS with it, and reads .apkg zips. Built with the Switch 2 environment over the
# KaiRadio image (it has libcurl and the libounce devkit):
#   docker build -t kaicards-devkit mupdf
# Left out: JavaScript in PDFs (mujs), OCR (tesseract), barcodes, the document
# writers (extract), and the extra script fonts (tofu, tofu_cjk): books bring
# their fonts, and Chinese, Japanese and Korean come from the console's own
# fonts (main.c), not a 25 MB copy in the NRO.
# The Switch 1 portlibs carry an old MuPDF (1.17): its headers are kept out
# of the build, and this one goes to the Switch 2 portlibs, which come first.
ARG DEVKIT_IMAGE=kairadio-devkit:latest
FROM ${DEVKIT_IMAGE}

ARG MUPDF_VERSION=1.28.6
ARG MUPDF_SHA256=dc85000640a45d90ca9b77b061f6ca67cce0c4d4fbecf8819647baf573eef101

WORKDIR /tmp/mupdf
RUN curl -fsSL -o mupdf.tar.gz "https://mupdf.com/downloads/archive/mupdf-${MUPDF_VERSION}-source.tar.gz" \
 && echo "${MUPDF_SHA256}  mupdf.tar.gz" | sha256sum -c - \
 && tar xzf mupdf.tar.gz --strip-components=1 && rm mupdf.tar.gz

# What newlib does differently, in a header included first (switch_compat.h):
# its <sys/types.h> defines quad as quad_t, which breaks MuPDF's fz_quad fields;
# and it has no timegm (PDF dates), so here is one for UTC.
COPY switch_compat.h /tmp/mupdf/switch_compat.h

# KaiCards' one change to MuPDF (AGPL, like MuPDF): text-decoration: overline, which decks use to
# mark a word's pitch accent.
COPY kaicards-overline.patch /tmp/mupdf/kaicards-overline.patch
RUN cd /tmp/mupdf && patch -p1 < kaicards-overline.patch

RUN . /opt/devkitpro/switch2vars.sh \
 && export PKG_CONFIG_PATH=/opt/devkitpro/portlibs/switch/lib/pkgconfig PKG_CONFIG_LIBDIR=/opt/devkitpro/portlibs/switch/lib/pkgconfig \
 && make -j"$(nproc)" OS=switch2 build=release archive=yes \
      CC=aarch64-none-elf-gcc CXX=aarch64-none-elf-g++ AR=aarch64-none-elf-ar \
      HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no HAVE_PTHREAD=no HAVE_OBJCOPY=no \
      mujs=no tesseract=no barcode=no extract=no tofu=yes tofu_cjk=yes \
      XCFLAGS="-include /tmp/mupdf/switch_compat.h -D__SWITCH__ -D__SWITCH2__ -isystem $DEVKITPRO/libounce/include $CFLAGS -DFZ_ENABLE_JS=0 -DFZ_ENABLE_ICC=1" \
      libs \
 && make OS=switch2 build=release archive=yes prefix="$PORTLIBS_PREFIX" \
      mujs=no tesseract=no barcode=no extract=no tofu=yes tofu_cjk=yes install-libs \
 && cp COPYING "$PORTLIBS_PREFIX/include/mupdf/COPYING-AGPL-3.0.txt" \
 && rm -rf /tmp/mupdf

# libwebp's decoder, for WebP pictures in cards: devkitPro's package is 1.0.2 (2021), from before CVE-2023-4863's fix.
ARG WEBP_VERSION=1.6.0
ARG WEBP_SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564
RUN mkdir -p /tmp/libwebp && cd /tmp/libwebp \
 && curl -fsSL -o /tmp/libwebp.tar.gz "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-${WEBP_VERSION}.tar.gz" \
 && echo "${WEBP_SHA256}  /tmp/libwebp.tar.gz" | sha256sum -c - \
 && tar xzf /tmp/libwebp.tar.gz --strip-components=1 && rm /tmp/libwebp.tar.gz \
 && . /opt/devkitpro/switch2vars.sh \
 && make -f makefile.unix -j"$(nproc)" CC=aarch64-none-elf-gcc AR=aarch64-none-elf-ar EXTRA_FLAGS= EXTRA_LIBS= \
      CFLAGS="-O2 -I. -Isrc -DNDEBUG -fstack-protector-strong -fwrapv $CFLAGS" src/libwebpdecoder.a \
 && mkdir -p "$PORTLIBS_PREFIX/include/webp" && cp src/webp/decode.h src/webp/types.h "$PORTLIBS_PREFIX/include/webp/" \
 && cp src/libwebpdecoder.a "$PORTLIBS_PREFIX/lib/" && rm -rf /tmp/libwebp
WORKDIR /src
