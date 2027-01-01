// Unico componente che crea file. Estrae in una cartella di appoggio e poi pubblica.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "journal.h"
#include "types.h"

namespace dz {

class Destination final : public EntrySink {
public:
    Destination(const std::wstring& archivePath, const Limits& limits, const std::wstring& journalDir = {},
                Progress* progress = nullptr)
        : archive_(archivePath), journalDir_(journalDir), limits_(limits), progress_(progress) {}
    ~Destination() override;  // se non pubblicata, elimina solo cio' che ha creato

    // source: l'archivio gia' aperto da chi coordina (dimensione e marchio si leggono da li').
    Status Prepare(void* source = nullptr);
    std::uint64_t SkippedLinks() const { return links_; }
    void AddInput(std::uint64_t bytes) override { input_ += bytes; }
    Status Expect(std::uint64_t totalBytes) override;
    Status Begin(const Entry& entry) override;
    Status Write(const void* data, std::size_t size) override;
    Status End() override;
    Status Publish(std::wstring& result);

    const std::vector<std::wstring>& Warnings() const { return warnings_; }

    // Solo prove: chiamata tra il controllo della cartella di appoggio e la rinomina.
    std::function<void()> beforeRename;
    // Solo prove: se presente, e' lo spazio libero al posto di quello letto dal disco.
    std::function<std::uint64_t()> freeSpace;

private:
    Status Check(std::uint64_t outputBytes) const;
    Status CheckFreeSpace(std::uint64_t needed) const;
    Status MarkOfTheWeb(void* parent, const std::wstring& name);
    void Own(void* handle);
    Status ReadOrigin(void* source);
    bool OnlyOwned(void* directory, int depth) const;
    bool Unchanged(void* item) const;
    void Remember(void* file);
    void CloseFile();

    std::wstring archive_, journalDir_, folder_, stagingName_;
    Limits limits_;
    Progress* progress_;
    Journal journal_;
    std::set<fs::Id> owned_;
    // Dimensione e data dei file come li abbiamo lasciati.
    struct Stamp { std::int64_t size, written; };
    std::map<fs::Id, Stamp> stamps_;
    void* parent_ = nullptr;   // cartella dell'archivio
    void* staging_ = nullptr;  // cartella di appoggio
    void* file_ = nullptr;
    void* fileParent_ = nullptr;
    std::wstring fileName_;
    std::optional<std::uint64_t> mtime_;
    std::string zone_;  // contenuto di Zone.Identifier dell'archivio
    bool streams_ = false;
    bool stable_ = false;  // NTFS o ReFS: gli identificativi dei file non cambiano
    bool published_ = false;
    std::uint64_t input_ = 0, bytes_ = 0, entries_ = 0, links_ = 0, nextSpaceCheck_ = 0;
    std::vector<std::wstring> warnings_;
};

}  // namespace dz
