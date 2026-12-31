// Lato padre del protocollo. Il worker e' considerato compromesso: ogni messaggio e' convalidato
// per tipo, lunghezza, ordine e numero.
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "protocol.h"
#include "types.h"

namespace dz {

struct JobInfo {
    Format format = Format::Unknown;
    bool describe = false;
    bool diagnostics = false;   // chi chiama vuole le righe diagnostiche (non va al worker)
    Limits limits;
    std::wstring name;          // nome del file principale
    std::uint64_t handle = 0;   // handle in sola lettura, gia' duplicato nel worker
    std::uint64_t size = 0;
};

struct ServeContext {
    EntrySink& sink;
    // Consegna un volume al worker; false se il nome non e' ammesso o il file non c'e'.
    std::function<bool(const std::wstring& name, std::uint64_t& handle, std::uint64_t& size)> volume;
    PasswordProvider* passwords = nullptr;
    std::function<void()> ready;            // al primo messaggio del worker
    std::function<bool()> cancelled;
    std::vector<std::wstring> lines;        // diagnostica (--describe)
};

// Ok solo se il worker conclude regolarmente e il sink non ha obiezioni.
Status Serve(ipc::Channel& channel, const JobInfo& job, ServeContext& context);

}  // namespace dz
