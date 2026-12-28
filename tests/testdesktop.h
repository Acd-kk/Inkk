#pragma once

#include <QtGlobal>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <string>

// Keep native Qt tests (including popup windows) off the user's input desktop.
class TestDesktop
{
public:
    TestDesktop() = default;
    TestDesktop(const TestDesktop &) = delete;
    TestDesktop &operator=(const TestDesktop &) = delete;
    ~TestDesktop()
    {
        if (isolated) SetThreadDesktop(original);
        if (desk) CloseDesktop(desk);
    }

private:
    const HDESK original = GetThreadDesktop(GetCurrentThreadId());
    const HDESK desk = CreateDesktopW((L"InkkTest_" + std::to_wstring(GetCurrentProcessId())).c_str(),
                                      nullptr,nullptr,0,GENERIC_ALL,nullptr);
public:
    const bool isolated = desk && SetThreadDesktop(desk);
};
#endif
