#include "pch.h"
#include "llm_qwen.h"
#include "llm_qwendlg.h"
#include "afxdialogex.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
    struct InferenceThreadParam
    {
        CLlmQwenDlg* dlg;
        std::wstring prompt;
    };

    CString Utf8ToCString(const std::string& utf8)
    {
        if (utf8.empty())
        {
            return CString();
        }

        const int wideLen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
        if (wideLen <= 0)
        {
            return CString();
        }

        CString result;
        LPWSTR buffer = result.GetBuffer(wideLen);
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), buffer, wideLen);
        result.ReleaseBuffer(wideLen);
        return result;
    }

    std::wstring CStringToWString(const CString& text)
    {
        return std::wstring(text.GetString());
    }
}

CLlmQwenDlg::CLlmQwenDlg(CWnd* pParent)
    : CDialogEx(IDD_LLM_QWEN_DIALOG, pParent)
{
}

void CLlmQwenDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_EDIT_INPUT, m_editInput);
    DDX_Control(pDX, IDC_EDIT_OUTPUT, m_editOutput);
    DDX_Control(pDX, IDC_STATIC_STATUS, m_staticStatus);
}

BEGIN_MESSAGE_MAP(CLlmQwenDlg, CDialogEx)
    ON_BN_CLICKED(IDC_BTN_RUN, &CLlmQwenDlg::OnBnClickedBtnRun)
    ON_BN_CLICKED(IDC_BTN_CLEAR, &CLlmQwenDlg::OnBnClickedBtnClear)
    ON_MESSAGE(WM_INFERENCE_TOKEN, &CLlmQwenDlg::OnInferenceToken)
    ON_MESSAGE(WM_INFERENCE_DONE, &CLlmQwenDlg::OnInferenceDone)
    ON_MESSAGE(WM_INFERENCE_ERROR, &CLlmQwenDlg::OnInferenceError)
END_MESSAGE_MAP()

BOOL CLlmQwenDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    SetWindowText(_T("千问 Qwen3.5-2B 本地对话"));

    m_editInput.SetLimitText(0);
    m_editOutput.SetLimitText(0);

    m_engine = std::make_unique<QwenEngine>();
    SetStatusText(_T("就绪。首次推理会自动加载模型，可能需要数十秒。"));

    return TRUE;
}

void CLlmQwenDlg::SetUiBusy(bool busy)
{
    GetDlgItem(IDC_BTN_RUN)->EnableWindow(!busy);
    GetDlgItem(IDC_BTN_CLEAR)->EnableWindow(!busy);
    m_editInput.EnableWindow(!busy);
}

void CLlmQwenDlg::AppendOutputText(const CString& text)
{
    if (text.IsEmpty())
    {
        return;
    }

    const int length = m_editOutput.GetWindowTextLength();
    m_editOutput.SetSel(length, length);
    m_editOutput.ReplaceSel(text);
}

void CLlmQwenDlg::SetStatusText(const CString& text)
{
    m_staticStatus.SetWindowText(text);
}

void CLlmQwenDlg::OnBnClickedBtnRun()
{
    if (m_running.load())
    {
        return;
    }

    CString input;
    m_editInput.GetWindowText(input);
    input.Trim();
    if (input.IsEmpty())
    {
        AfxMessageBox(_T("请输入内容后再点击【确定】。"), MB_ICONINFORMATION);
        return;
    }

    m_editOutput.SetWindowText(_T(""));
    m_accumulatedOutput.Empty();

    m_running = true;
    SetUiBusy(true);
    SetStatusText(_T("正在推理，请稍候..."));

    auto* param = new InferenceThreadParam{ this, CStringToWString(input) };
    AfxBeginThread(InferenceThreadProc, param);
}

void CLlmQwenDlg::OnBnClickedBtnClear()
{
    if (m_running.load())
    {
        return;
    }

    m_editInput.SetWindowText(_T(""));
    m_editOutput.SetWindowText(_T(""));
    m_accumulatedOutput.Empty();
    SetStatusText(_T("已清屏。"));
}

LRESULT CLlmQwenDlg::OnInferenceToken(WPARAM /*wParam*/, LPARAM lParam)
{
    auto* token = reinterpret_cast<CString*>(lParam);
    if (token != nullptr)
    {
        AppendOutputText(*token);
        m_accumulatedOutput += *token;
        delete token;
    }
    return 0;
}

LRESULT CLlmQwenDlg::OnInferenceDone(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
    m_running = false;
    SetUiBusy(false);
    SetStatusText(_T("推理完成。"));
    return 0;
}

LRESULT CLlmQwenDlg::OnInferenceError(WPARAM /*wParam*/, LPARAM lParam)
{
    auto* message = reinterpret_cast<CString*>(lParam);
    m_running = false;
    SetUiBusy(false);

    CString errorText = message != nullptr ? *message : _T("未知错误");
    if (message != nullptr)
    {
        delete message;
    }

    AppendOutputText(_T("\r\n[错误] ") + errorText);
    SetStatusText(_T("推理失败。"));
    AfxMessageBox(errorText, MB_ICONERROR);
    return 0;
}

UINT CLlmQwenDlg::InferenceThreadProc(LPVOID param)
{
    std::unique_ptr<InferenceThreadParam> ctx(reinterpret_cast<InferenceThreadParam*>(param));
    CLlmQwenDlg* dlg = ctx->dlg;
    HWND hwnd = dlg->GetSafeHwnd();

    try
    {
        if (!dlg->m_engine->EnsureLoaded())
        {
            auto* err = new CString(Utf8ToCString(dlg->m_engine->GetLastError()));
            ::PostMessage(hwnd, WM_INFERENCE_ERROR, 0, reinterpret_cast<LPARAM>(err));
            return 0;
        }

        const bool ok = dlg->m_engine->Generate(
            ctx->prompt,
            [hwnd](const std::string& tokenUtf8)
            {
                auto* token = new CString(Utf8ToCString(tokenUtf8));
                ::PostMessage(hwnd, WM_INFERENCE_TOKEN, 0, reinterpret_cast<LPARAM>(token));
            });

        if (!ok)
        {
            auto* err = new CString(Utf8ToCString(dlg->m_engine->GetLastError()));
            ::PostMessage(hwnd, WM_INFERENCE_ERROR, 0, reinterpret_cast<LPARAM>(err));
            return 0;
        }

        ::PostMessage(hwnd, WM_INFERENCE_DONE, 0, 0);
    }
    catch (const std::exception& ex)
    {
        auto* err = new CString(Utf8ToCString(ex.what()));
        ::PostMessage(hwnd, WM_INFERENCE_ERROR, 0, reinterpret_cast<LPARAM>(err));
    }
    catch (...)
    {
        auto* err = new CString(_T("推理过程中发生未知异常。"));
        ::PostMessage(hwnd, WM_INFERENCE_ERROR, 0, reinterpret_cast<LPARAM>(err));
    }

    return 0;
}
