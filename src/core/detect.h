// Riconoscimento del formato dai primi byte. Puro: usato dal padre e, per i TAR, dal worker.
#pragma once
#include <cstddef>

#include "types.h"

namespace dz {

bool LooksLikeTar(const unsigned char* block);  // almeno 512 byte
Format DetectBytes(const unsigned char* head, std::size_t size);

}  // namespace dz
