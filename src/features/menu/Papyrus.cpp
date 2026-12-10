#include "Papyrus.h"
#include "GameThread.h"

namespace DovahMenu::Papyrus
{
    namespace
    {
        class Reply final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit Reply(Done a_done) : m_done(std::move(a_done)) {}

            void operator()(RE::BSScript::Variable a_result) override
            {
                Value value;
                if (a_result.IsBool()) {
                    value.valid = value.isBool = true;
                    value.b = a_result.GetBool();
                } else if (a_result.IsInt()) {
                    value.valid = value.isInt = true;
                    value.i = a_result.GetSInt();
                } else if (a_result.IsString()) {
                    value.valid = value.isString = true;
                    value.s = std::string(a_result.GetString());
                }
                // The VM may call this on its own thread, and its reply may start the next call: always
                // hand it to the game thread at the next frame, never inline (each hop waits for the VM).
                GameThread::Queue("a Papyrus reply", [done = m_done, value = std::move(value)]() { done(value); });
            }

            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            Done m_done;
        };
    }

    std::optional<std::int32_t> ReadInt(RE::TESForm* a_form, const char* a_script, const char* a_property, std::string& a_why)
    {
        GameThread::Check("reading a Papyrus property");
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy || !a_form) {
            a_why = a_form ? "the Papyrus VM isn't up" : "there's no form";
            return std::nullopt;
        }
        const auto handle = policy->GetHandleForObject(a_form->GetFormType(), a_form);
        if (handle == policy->EmptyHandle()) {
            a_why = std::format("form {:08X} has no script handle", a_form->GetFormID());
            return std::nullopt;
        }
        RE::BSTSmartPointer<RE::BSScript::Object> object;
        if (!vm->FindBoundObject(handle, a_script, object) || !object) {
            a_why = std::format("form {:08X} has no {} script", a_form->GetFormID(), a_script);
            return std::nullopt;
        }
        const auto* value = object->GetProperty(a_property);
        if (!value) {
            a_why = std::format("{} has no {} property", a_script, a_property);
            return std::nullopt;
        }
        if (!value->IsInt()) {
            a_why = std::format("{}.{} holds no Int", a_script, a_property);
            return std::nullopt;
        }
        return value->GetSInt();
    }

    namespace detail
    {
        bool Dispatch(const char* a_class, const char* a_function, RE::BSScript::IFunctionArguments* a_args, Done a_done)
        {
            GameThread::Check("starting a Papyrus call");
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                logger::warn("DovahMenu: Papyrus {}.{}: no VM", a_class, a_function);
                return false;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> reply{ new Reply(std::move(a_done)) };
            if (!vm->DispatchStaticCall(a_class, a_function, a_args, reply)) {
                logger::warn("DovahMenu: Papyrus {}.{} could not be started (is the script installed?)", a_class, a_function);
                return false;
            }
            return true;
        }

        bool DispatchMethod(RE::TESForm* a_form, const char* a_script, const char* a_function, RE::BSScript::IFunctionArguments* a_args,
                            Done a_done)
        {
            GameThread::Check("starting a Papyrus method call");
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a_form) {
                logger::warn("DovahMenu: Papyrus {}.{}: {}", a_script, a_function, a_form ? "no VM" : "no form");
                return false;
            }
            const auto handle = policy->GetHandleForObject(a_form->GetFormType(), a_form);
            if (handle == policy->EmptyHandle()) {
                logger::warn("DovahMenu: Papyrus {}.{}: form {:08X} has no script handle", a_script, a_function, a_form->GetFormID());
                return false;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> reply{ new Reply(std::move(a_done)) };
            if (!vm->DispatchMethodCall(handle, a_script, a_function, a_args, reply)) {
                logger::warn("DovahMenu: Papyrus {}.{} on form {:08X} could not be started (is the script attached?)", a_script, a_function,
                             a_form->GetFormID());
                return false;
            }
            return true;
        }
    }
}
