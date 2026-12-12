#include "Psyche/World.h"

#include "Psyche/Model.h"

namespace Animus::Psyche
{
    WorldLog* WorldLog::GetSingleton()
    {
        static WorldLog s;
        return &s;
    }

    std::uint32_t WorldLog::Add(WorldEvent a_event)
    {
        std::scoped_lock lk(_lock);
        a_event.id = _nextId++;
        if (a_event.time <= 0.0f) {
            a_event.time = NowHours();
        }
        _events.push_back(std::move(a_event));
        Prune();
        return _nextId - 1;
    }

    std::vector<WorldEvent> WorldLog::Since(std::uint32_t a_cursor) const
    {
        std::scoped_lock        lk(_lock);
        std::vector<WorldEvent> out;
        for (const auto& e : _events) {
            if (e.id > a_cursor) {
                out.push_back(e);
            }
        }
        return out;
    }

    std::uint32_t WorldLog::LastId() const
    {
        std::scoped_lock lk(_lock);
        return _nextId - 1;
    }

    std::vector<WorldEvent> WorldLog::Recent(std::size_t a_max) const
    {
        std::scoped_lock lk(_lock);
        const auto       n = std::min(a_max, _events.size());
        return { _events.end() - static_cast<std::ptrdiff_t>(n), _events.end() };
    }

    void WorldLog::Prune()
    {
        const float now = NowHours();
        std::erase_if(_events, [now](const WorldEvent& e) { return now - e.time > 24.0f * 45.0f; });
        if (_events.size() > 500) {
            _events.erase(_events.begin(), _events.begin() + static_cast<std::ptrdiff_t>(_events.size() - 500));
        }
    }

    void WorldLog::Save(SKSE::SerializationInterface* a_intfc)
    {
        std::scoped_lock lk(_lock);
        if (!a_intfc->OpenRecord(kRecord, kVersion)) {
            return;
        }
        a_intfc->WriteRecordData(_nextId);
        const auto count = static_cast<std::uint32_t>(_events.size());
        a_intfc->WriteRecordData(count);
        for (const auto& e : _events) {
            a_intfc->WriteRecordData(e.id);
            a_intfc->WriteRecordData(static_cast<std::uint8_t>(e.type));
            a_intfc->WriteRecordData(e.time);
            a_intfc->WriteRecordData(e.location);
            a_intfc->WriteRecordData(e.subject);
            a_intfc->WriteRecordData(e.cause);
            a_intfc->WriteRecordData(static_cast<std::uint8_t>(e.causeKnown));
            a_intfc->WriteRecordData(e.strength);
            const auto len = static_cast<std::uint32_t>(e.text.size());
            a_intfc->WriteRecordData(len);
            a_intfc->WriteRecordData(e.text.data(), len);
        }
    }

    bool WorldLog::LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kRecord) {
            return false;
        }
        std::scoped_lock lk(_lock);
        _events.clear();
        if (a_version != kVersion) {
            return true;
        }
        a_intfc->ReadRecordData(_nextId);
        std::uint32_t count = 0;
        a_intfc->ReadRecordData(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            WorldEvent   e;
            std::uint8_t type = 0, known = 0;
            a_intfc->ReadRecordData(e.id);
            a_intfc->ReadRecordData(type);
            a_intfc->ReadRecordData(e.time);
            a_intfc->ReadRecordData(e.location);
            a_intfc->ReadRecordData(e.subject);
            a_intfc->ReadRecordData(e.cause);
            a_intfc->ReadRecordData(known);
            a_intfc->ReadRecordData(e.strength);
            std::uint32_t len = 0;
            a_intfc->ReadRecordData(len);
            e.text.resize(len);
            if (len) {
                a_intfc->ReadRecordData(e.text.data(), len);
            }
            e.type       = static_cast<WorldEventType>(type);
            e.causeKnown = known != 0;
            RE::FormID r = 0;
            if (e.location && a_intfc->ResolveFormID(e.location, r)) e.location = r;
            if (e.subject && a_intfc->ResolveFormID(e.subject, r)) e.subject = r;
            if (e.cause && a_intfc->ResolveFormID(e.cause, r)) e.cause = r;
            _events.push_back(std::move(e));
        }
        return true;
    }

    void WorldLog::Revert()
    {
        std::scoped_lock lk(_lock);
        _events.clear();
        _nextId = 1;
    }

    bool LocationWithin(RE::BGSLocation* a_inner, RE::BGSLocation* a_outer)
    {
        if (!a_inner || !a_outer) {
            return false;
        }
        for (auto* loc = a_inner; loc; loc = loc->parentLoc) {
            if (loc == a_outer) {
                return true;
            }
        }
        return false;
    }
}
