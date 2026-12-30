// Copyright Cashew 3DS Project. GPL-2.0-or-later.
// Ponte Android do port de X/Y: só a biblioteca cashew_xy, sem o emulador (nem Dynarmic, nem o núcleo do 3DS).
#include <jni.h>
#include <cstdio>
#include <string>
#include <vector>
#include "garc.h"

extern "C" JNIEXPORT jstring JNICALL Java_org_citra_citra_1emu_xy_XYPort_inspect(JNIEnv* env, jclass,
                                                                                jbyteArray data) {
    const jsize size = data ? env->GetArrayLength(data) : 0;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size > 0) env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte*>(bytes.data()));
    const auto summary = Cashew::XY::Inspect(bytes);
    std::string out;
    if (!summary) {
        out = "erro\tnão é um GARC do X/Y, ou está truncado ou corrompido";
    } else {
        char line[96];
        std::snprintf(line, sizeof(line), "ok\t%u\t%llu\n", summary->files,
                      static_cast<unsigned long long>(summary->data_bytes));
        out = line;
        // As primeiras entradas (a tela mostra uma lista curta)
        for (std::size_t i = 0; i < summary->entries.size() && i < 300; ++i) {
            const auto& e = summary->entries[i];
            std::snprintf(line, sizeof(line), "%u\t%u\t%u\n", e.index, e.variants, e.first_size);
            out += line;
        }
    }
    return env->NewStringUTF(out.c_str());
}
