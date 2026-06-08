#pragma once

#include "QwenEngine.h"
#include <atomic>
#include <memory>
#include <string>

class CLlmQwenDlg : public CDialogEx
{
public:
    CLlmQwenDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_LLM_QWEN_DIALOG };
#endif

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();

    DECLARE_MESSAGE_MAP()

    afx_msg void OnBnClickedBtnRun();
    afx_msg void OnBnClickedBtnClear();
    afx_msg LRESULT OnInferenceToken(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnInferenceDone(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnInferenceError(WPARAM wParam, LPARAM lParam);

private:
    void SetUiBusy(bool busy);
    void AppendOutputText(const CString& text);
    void SetStatusText(const CString& text);
    static UINT InferenceThreadProc(LPVOID param);

    CEdit m_editInput;
    CEdit m_editOutput;
    CStatic m_staticStatus;

    std::unique_ptr<QwenEngine> m_engine;
    std::atomic<bool> m_running{ false };
    CString m_accumulatedOutput;

    static constexpr UINT WM_INFERENCE_TOKEN = WM_USER + 100;
    static constexpr UINT WM_INFERENCE_DONE = WM_USER + 101;
    static constexpr UINT WM_INFERENCE_ERROR = WM_USER + 102;
};
