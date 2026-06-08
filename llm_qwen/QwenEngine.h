#pragma once

#include <functional>
#include <mutex>
#include <string>

class QwenEngine
{
public:
    QwenEngine();
    ~QwenEngine();

    QwenEngine(const QwenEngine&) = delete;
    QwenEngine& operator=(const QwenEngine&) = delete;

    bool EnsureLoaded();
    bool Generate(const std::wstring& userPrompt, const std::function<void(const std::string&)>& onToken);
    const std::string& GetLastError() const { return m_lastError; }

private:
    bool LoadModel();
    void UnloadModel();
    std::string ResolveModelPath() const;
    std::string BuildPrompt(const std::wstring& userPrompt) const;
    void SetError(const std::string& message);

    void* m_model = nullptr;
    void* m_context = nullptr;
    void* m_sampler = nullptr;
    bool m_backendInitialized = false;
    std::string m_lastError;
    std::mutex m_mutex;
};
