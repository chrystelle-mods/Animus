#pragma once

// Animus — Papyrus native registration (the public "Animus" API class).

namespace Animus::Papyrus
{
    bool Bind(RE::BSScript::IVirtualMachine* a_vm);
    bool BindPsyche(RE::BSScript::IVirtualMachine* a_vm);
}
