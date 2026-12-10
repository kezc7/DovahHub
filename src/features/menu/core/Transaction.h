#pragma once
#include <functional>

namespace DovahMenu::Core
{
    enum class CommitResult { Saved, BindFailed, WriteFailed, RollbackFailed };
    inline CommitResult CommitSetting(const std::function<bool()>& a_bind, const std::function<bool()>& a_write,
                                     const std::function<bool()>& a_restore)
    {
        if (!a_bind()) { return CommitResult::BindFailed; }
        if (a_write()) { return CommitResult::Saved; }
        return a_restore() ? CommitResult::WriteFailed : CommitResult::RollbackFailed;
    }
}
