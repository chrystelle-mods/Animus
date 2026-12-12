#pragma once

// Native helpers and saved data for the SexLab Aroused / OSL Aroused interface scripts.
namespace Animus::Psyche::Legacy
{
    bool Bind(RE::BSScript::IVirtualMachine* a_vm);

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
