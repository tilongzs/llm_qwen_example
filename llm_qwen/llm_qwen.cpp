#include "pch.h"
#include "framework.h"
#include "llm_qwen.h"
#include "llm_qwendlg.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

CLlmQwenApp theApp;

BEGIN_MESSAGE_MAP(CLlmQwenApp, CWinApp)
END_MESSAGE_MAP()

CLlmQwenApp::CLlmQwenApp() noexcept
{
}

BOOL CLlmQwenApp::InitInstance()
{
    INITCOMMONCONTROLSEX InitCtrls;
    InitCtrls.dwSize = sizeof(InitCtrls);
    InitCtrls.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&InitCtrls);

    CWinApp::InitInstance();

    AfxEnableControlContainer();

    CLlmQwenDlg dlg;
    m_pMainWnd = &dlg;
    INT_PTR nResponse = dlg.DoModal();
    if (nResponse == IDOK)
    {
    }
    else if (nResponse == IDCANCEL)
    {
    }

    return FALSE;
}
