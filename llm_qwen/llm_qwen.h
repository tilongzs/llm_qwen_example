#pragma once

#ifndef __AFXWIN_H__
#error "在包含此文件之前包含 'pch.h' 以生成 PCH"
#endif

#include "resource.h"

class CLlmQwenApp : public CWinApp
{
public:
    CLlmQwenApp() noexcept;

public:
    BOOL InitInstance() override;

    DECLARE_MESSAGE_MAP()
};

extern CLlmQwenApp theApp;
