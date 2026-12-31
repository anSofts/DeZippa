// Unico componente che crea file. Estrae in una cartella di appoggio e poi pubblica.
#pragma once
#include <string>
#include <vector>

#include "types.h"

namespace dz {

class Destination final : public EntrySink {
public:
    Destination(const std::wstring& archivePath, const Limits& limits) : archive_(archivePath), limits_(limits) {}
    ~Destination() override;  // rimuove la cartella di appoggio se non pubblicata

    Status Prepare();
    Status Begin(const Entry& entry) override;
    Status Write(const void* data, std::size_t size) override;
    Status End() override;
    Status Publish(std::wstring& result);

    const std::vector<std::wstring>& Warnings() const { return warnings_; }

private:
    Status MarkOfTheWeb(void* parent, const std::wstring& name);
    void CloseFile();

    std::wstring archive_, folder_, stagingName_;
    Limits limits_;
    void* parent_ = nullptr;   // cartella dell'archivio
    void* staging_ = nullptr;  // cartella di appoggio
    void* file_ = nullptr;
    void* fileParent_ = nullptr;
    std::wstring fileName_;
    std::optional<std::uint64_t> mtime_;
    std::string zone_;  // contenuto di Zone.Identifier dell'archivio
    bool streams_ = false;
    bool published_ = false;
    std::uint64_t bytes_ = 0, entries_ = 0;
    std::vector<std::wstring> warnings_;
};

}  // namespace dz
