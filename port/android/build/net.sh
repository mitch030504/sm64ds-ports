#!/bin/bash
# port/android/build/net.sh: OpenSSL and curl for Android, static, into $A/net/out (3 minutes); the sources come from their projects' releases on GitHub (gh). For x86/win_net.c and mods.c
set -e; . "$(dirname "$0")/env.sh"; mkdir -p src "$A/net"; export ANDROID_NDK_ROOT=$NDK PATH=$T/bin:$PATH
O=openssl-3.5.10 C=8.24.0; s=$PWD/src; cd "$A/net"; out=$PWD/out
[ -e "$s/$O.tar.gz" ] || gh release download "$O" --repo openssl/openssl -D "$s" -p "$O.tar.gz" -p "$O.tar.gz.sha256"; [ "$(cut -c1-64 "$s/$O.tar.gz.sha256")" = "$(sha256sum "$s/$O.tar.gz" | cut -c1-64)" ]
[ -e "$s/curl-$C.tar.xz" ] || gh release download "curl-${C//./_}" --repo curl/curl -D "$s" -p "curl-$C.tar.xz"
echo "fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174  $s/curl-$C.tar.xz" | sha256sum -c --quiet
rm -rf o c cb; mkdir o c; tar xzf "$s/$O.tar.gz" -C o --strip-components=1; tar xJf "$s/curl-$C.tar.xz" -C c --strip-components=1
(cd o && ./Configure $OSSL -D__ANDROID_API__=29 no-shared no-tests no-apps no-docs no-engine no-legacy no-ssl3 no-dtls no-comp --prefix="$out" --libdir=lib && nice make -j4 build_libs && make install_dev) > o.log 2>&1
cmake -S c -B cb -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=$ABI -DANDROID_PLATFORM=29 -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON \
    -DCURL_USE_OPENSSL=ON -DOPENSSL_INCLUDE_DIR="$out/include" -DOPENSSL_CRYPTO_LIBRARY="$out/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$out/lib/libssl.a" -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF -DCURL_ZLIB=ON -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF \
    -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCMAKE_INSTALL_PREFIX="$out" > c.log 2>&1; nice ninja -C cb -j4 install >> c.log 2>&1; ls -la "$out"/lib/*.a
