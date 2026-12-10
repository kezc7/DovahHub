#pragma once
// Calling Papyrus from C++: global functions (Magelight's script tier is how an un-adopted manifest
// mod's view gets opened) and, for DMN-33's direct routes, a method on the script attached to a form.
// The result arrives on the game thread.

#include <cstdint>
#include <optional>
#include <string>

namespace DovahMenu::Papyrus
{
    struct Value
    {
        bool valid = false;  // a value of a known type came back
        bool isBool = false;
        bool isInt = false;
        bool isString = false;
        bool b = false;
        std::int32_t i = 0;
        std::string s;
    };

    using Done = std::function<void(const Value&)>;

    namespace detail
    {
        bool Dispatch(const char* a_class, const char* a_function, RE::BSScript::IFunctionArguments* a_args, Done a_done);
        bool DispatchMethod(RE::TESForm* a_form, const char* a_script, const char* a_function, RE::BSScript::IFunctionArguments* a_args,
                            Done a_done);
    }

    // False when the VM is not up (no save loaded) or the call could not start; a_done then never runs.
    template <class... Args>
    bool CallStatic(const char* a_class, const char* a_function, Done a_done, Args&&... a_args)
    {
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{ RE::MakeFunctionArguments(std::decay_t<Args>(std::forward<Args>(a_args))...) };
        return detail::Dispatch(a_class, a_function, args.get(), std::move(a_done));
    }

    // DMN-36: the Int value of a_property (an auto property, or one backed by a variable) of the a_script attached to
    // a_form, read from the script object without a call: a function of that script stuck on the VM can't hold it
    // up. nullopt, with a_why, when there's no VM, no such script on the form, no such property, or no Int in it.
    // Game thread.
    std::optional<std::int32_t> ReadInt(RE::TESForm* a_form, const char* a_script, const char* a_property, std::string& a_why);

    // a_script's a_function on a_form (a quest with that script attached). False when the VM is not up, the
    // form has no script handle, or the call could not start; a_done then never runs.
    template <class... Args>
    bool CallMethod(RE::TESForm* a_form, const char* a_script, const char* a_function, Done a_done, Args&&... a_args)
    {
        std::unique_ptr<RE::BSScript::IFunctionArguments> args{ RE::MakeFunctionArguments(std::decay_t<Args>(std::forward<Args>(a_args))...) };
        return detail::DispatchMethod(a_form, a_script, a_function, args.get(), std::move(a_done));
    }
}
