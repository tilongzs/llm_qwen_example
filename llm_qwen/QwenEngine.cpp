#include "pch.h"
#include "QwenEngine.h"

#include <cstring>
#include <filesystem>
#include <sstream>
#include <thread>
#include <vector>

#include "llama.h"

namespace fs = std::filesystem;

namespace
{
    std::string WideToUtf8(const std::wstring& text)
    {
        if (text.empty())
        {
            return {};
        }

        const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    fs::path GetExecutableDirectory()
    {
        wchar_t buffer[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (len == 0 || len >= MAX_PATH)
        {
            return fs::current_path();
        }
        return fs::path(buffer).parent_path();
    }

    constexpr const char* kThinkingOpen = "<think>";
    constexpr const char* kThinkingClose = "</think>";

    std::wstring BuildCurrentDateContext()
    {
        SYSTEMTIME st{};
        GetLocalTime(&st);

        static const wchar_t* kWeekdays[] = {
            L"日", L"一", L"二", L"三", L"四", L"五", L"六",
        };

        wchar_t buffer[160]{};
        swprintf_s(
            buffer,
            L"当前本地日期：%u 年 %u 月 %u 日，星期%s。"
            L"回答与日期、时间相关的问题时请以此为准，不要编造日期。",
            st.wYear,
            st.wMonth,
            st.wDay,
            kWeekdays[st.wDayOfWeek % 7]);
        return buffer;
    }

    // 按完整 UTF-8 码点切分，避免中文在 token 边界被截断产生乱码
    class Utf8SafeEmitter
    {
    public:
        explicit Utf8SafeEmitter(const std::function<void(const std::string&)>& onToken)
            : m_onToken(onToken)
        {
        }

        void Push(const std::string& piece)
        {
            if (piece.empty())
            {
                return;
            }

            m_pending += piece;
            EmitComplete();
        }

        void Flush()
        {
            EmitComplete();
            m_pending.clear();
        }

    private:
        static size_t Utf8CharLength(unsigned char lead)
        {
            if (lead < 0x80)
            {
                return 1;
            }
            if ((lead & 0xE0) == 0xC0)
            {
                return 2;
            }
            if ((lead & 0xF0) == 0xE0)
            {
                return 3;
            }
            if ((lead & 0xF8) == 0xF0)
            {
                return 4;
            }
            return 1;
        }

        void EmitComplete()
        {
            size_t index = 0;
            while (index < m_pending.size())
            {
                const size_t charLen = Utf8CharLength(static_cast<unsigned char>(m_pending[index]));
                if (index + charLen > m_pending.size())
                {
                    break;
                }

                m_onToken(m_pending.substr(index, charLen));
                index += charLen;
            }

            if (index > 0)
            {
                m_pending.erase(0, index);
            }
        }

        std::function<void(const std::string&)> m_onToken;
        std::string m_pending;
    };

    void StripControlMarkers(std::string& text)
    {
        static const char* kMarkers[] = {
            "<|im_end|>",
            "<|im_start|>",
            "<|endoftext|>",
        };

        for (const char* marker : kMarkers)
        {
            for (size_t pos = text.find(marker); pos != std::string::npos; pos = text.find(marker))
            {
                text.erase(pos, strlen(marker));
            }
        }
    }

    // 过滤流式输出中的思考标签（Qwen3.5 非思考模式）
    class ThinkingOutputFilter
    {
    public:
        void Push(const std::string& piece, const std::function<void(const std::string&)>& onToken)
        {
            if (piece.empty())
            {
                return;
            }

            m_buffer += piece;
            EmitReady(onToken);
        }

        void Flush(const std::function<void(const std::string&)>& onToken)
        {
            StripThinkingBlocks();
            if (!m_buffer.empty())
            {
                EmitClean(onToken);
            }
        }

    private:
        void EmitReady(const std::function<void(const std::string&)>& onToken)
        {
            for (;;)
            {
                StripThinkingBlocks();

                const size_t tagPos = m_buffer.find('<');
                if (tagPos == std::string::npos)
                {
                    if (!m_buffer.empty())
                    {
                        EmitClean(onToken);
                    }
                    return;
                }

                if (tagPos > 0)
                {
                    std::string chunk = m_buffer.substr(0, tagPos);
                    m_buffer.erase(0, tagPos);
                    EmitChunk(chunk, onToken);
                    continue;
                }

                if (StartsWith(m_buffer, kThinkingOpen) || StartsWith(m_buffer, kThinkingClose))
                {
                    return;
                }

                if (m_buffer.size() == 1)
                {
                    return;
                }

                EmitChunk(m_buffer.substr(0, 1), onToken);
                m_buffer.erase(0, 1);
            }
        }

        void EmitClean(const std::function<void(const std::string&)>& onToken)
        {
            EmitChunk(m_buffer, onToken);
            m_buffer.clear();
        }

        void EmitChunk(const std::string& chunk, const std::function<void(const std::string&)>& onToken)
        {
            std::string cleaned = chunk;
            StripControlMarkers(cleaned);
            if (!cleaned.empty())
            {
                onToken(cleaned);
            }
        }

        void StripThinkingBlocks()
        {
            for (;;)
            {
                const size_t openPos = m_buffer.find(kThinkingOpen);
                if (openPos == std::string::npos)
                {
                    return;
                }

                const size_t closePos = m_buffer.find(kThinkingClose, openPos + strlen(kThinkingOpen));
                if (closePos == std::string::npos)
                {
                    if (openPos > 0)
                    {
                        m_buffer.erase(0, openPos);
                    }
                    return;
                }

                const size_t eraseEnd = closePos + strlen(kThinkingClose);
                m_buffer.erase(openPos, eraseEnd - openPos);
            }
        }

        static bool StartsWith(const std::string& text, const char* prefix)
        {
            const size_t prefixLen = strlen(prefix);
            return text.size() >= prefixLen && text.compare(0, prefixLen, prefix) == 0;
        }

        std::string m_buffer;
    };
}

QwenEngine::QwenEngine() = default;

QwenEngine::~QwenEngine()
{
    UnloadModel();
    if (m_backendInitialized)
    {
        llama_backend_free();
        m_backendInitialized = false;
    }
}

void QwenEngine::SetError(const std::string& message)
{
    m_lastError = message;
}

std::string QwenEngine::ResolveModelPath() const
{
    const fs::path exeDir = GetExecutableDirectory();
    const std::vector<fs::path> candidates = {
        exeDir / L"models" / L"Qwen3.5-2B.Q4_K_M.gguf",
        exeDir / L".." / L"models" / L"Qwen3.5-2B.Q4_K_M.gguf",
        exeDir / L".." / L".." / L"models" / L"Qwen3.5-2B.Q4_K_M.gguf",
    };

    for (const auto& candidate : candidates)
    {
        std::error_code ec;
        if (fs::exists(candidate, ec))
        {
            return candidate.string();
        }
    }

    return (exeDir / "models" / "Qwen3.5-2B.Q4_K_M.gguf").string();
}

std::string QwenEngine::BuildPrompt(const std::wstring& userPrompt) const
{
    // Qwen3.5 非思考模式：注入系统日期，并预填空的 thinking 块
    std::ostringstream oss;
    oss << "<|im_start|>system\n"
        << WideToUtf8(BuildCurrentDateContext())
        << "<|im_end|>\n"
        << "<|im_start|>user\n"
        << WideToUtf8(userPrompt)
        << "<|im_end|>\n"
        << "<|im_start|>assistant\n"
        << "<think>\n\n</think>\n\n";
    return oss.str();
}

bool QwenEngine::LoadModel()
{
    if (m_model != nullptr)
    {
        return true;
    }

    if (!m_backendInitialized)
    {
        llama_backend_init();
        m_backendInitialized = true;
    }

    const std::string modelPath = ResolveModelPath();
    std::error_code ec;
    if (!fs::exists(modelPath, ec))
    {
        SetError(
            "未找到模型文件: " + modelPath +
            "\n请先运行 scripts\\setup.ps1，从 ModelScope (Qwen/Qwen3.5-2B) 下载并转换为 GGUF。");
        return false;
    }

    llama_model_params modelParams = llama_model_default_params();
    modelParams.n_gpu_layers = 0;

    auto* model = llama_model_load_from_file(modelPath.c_str(), modelParams);
    if (model == nullptr)
    {
        SetError("加载模型失败: " + modelPath);
        return false;
    }

    llama_context_params ctxParams = llama_context_default_params();
    ctxParams.n_ctx = 8192;
    ctxParams.n_batch = 512;
    ctxParams.n_threads = static_cast<int32_t>((std::max)(1u, std::thread::hardware_concurrency()));
    ctxParams.n_threads_batch = ctxParams.n_threads;

    auto* context = llama_init_from_model(model, ctxParams);
    if (context == nullptr)
    {
        llama_model_free(model);
        SetError("创建推理上下文失败。");
        return false;
    }

    auto sparams = llama_sampler_chain_default_params();
    auto* sampler = llama_sampler_chain_init(sparams);
    llama_sampler_chain_add(sampler, llama_sampler_init_temp(1.0f));
    llama_sampler_chain_add(sampler, llama_sampler_init_top_p(1.0f, 1));
    llama_sampler_chain_add(sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    m_model = model;
    m_context = context;
    m_sampler = sampler;
    m_lastError.clear();
    return true;
}

void QwenEngine::UnloadModel()
{
    if (m_sampler != nullptr)
    {
        llama_sampler_free(static_cast<llama_sampler*>(m_sampler));
        m_sampler = nullptr;
    }
    if (m_context != nullptr)
    {
        llama_free(static_cast<llama_context*>(m_context));
        m_context = nullptr;
    }
    if (m_model != nullptr)
    {
        llama_model_free(static_cast<llama_model*>(m_model));
        m_model = nullptr;
    }
}

bool QwenEngine::EnsureLoaded()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return LoadModel();
}

bool QwenEngine::Generate(const std::wstring& userPrompt, const std::function<void(const std::string&)>& onToken)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!LoadModel())
    {
        return false;
    }

    auto* model = static_cast<llama_model*>(m_model);
    auto* context = static_cast<llama_context*>(m_context);
    auto* sampler = static_cast<llama_sampler*>(m_sampler);

    const std::string prompt = BuildPrompt(userPrompt);
    const llama_vocab* vocab = llama_model_get_vocab(model);

    std::vector<llama_token> promptTokens(prompt.size() + 256);
    const int32_t nPromptTokens = llama_tokenize(
        vocab,
        prompt.c_str(),
        static_cast<int32_t>(prompt.size()),
        promptTokens.data(),
        static_cast<int32_t>(promptTokens.size()),
        true,
        true);

    if (nPromptTokens < 0)
    {
        SetError("分词失败，提示词过长。");
        return false;
    }
    promptTokens.resize(static_cast<size_t>(nPromptTokens));

    llama_batch batch = llama_batch_get_one(promptTokens.data(), nPromptTokens);
    if (llama_decode(context, batch) != 0)
    {
        SetError("模型解码失败。");
        return false;
    }

    ThinkingOutputFilter outputFilter;
    Utf8SafeEmitter utf8Emitter([&](const std::string& piece)
    {
        outputFilter.Push(piece, onToken);
    });

    constexpr int32_t kMaxNewTokens = 512;
    for (int32_t i = 0; i < kMaxNewTokens; ++i)
    {
        llama_token newToken = llama_sampler_sample(sampler, context, -1);
        llama_sampler_accept(sampler, newToken);

        if (llama_vocab_is_eog(vocab, newToken))
        {
            break;
        }

        if (llama_vocab_is_control(vocab, newToken))
        {
            continue;
        }

        char piece[256]{};
        const int32_t pieceLen = llama_token_to_piece(vocab, newToken, piece, sizeof(piece), 0, true);
        if (pieceLen > 0)
        {
            utf8Emitter.Push(std::string(piece, static_cast<size_t>(pieceLen)));
        }

        batch = llama_batch_get_one(&newToken, 1);
        if (llama_decode(context, batch) != 0)
        {
            SetError("生成过程中解码失败。");
            return false;
        }
    }

    utf8Emitter.Flush();
    outputFilter.Flush(onToken);
    m_lastError.clear();
    return true;
}
