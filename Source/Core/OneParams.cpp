#include "OneParams.h"

#include <sstream>

namespace vcab::one
{

const char* stagePrefix (Stage s)
{
    switch (s)
    {
        case Stage::denoise: return "dn_";
        case Stage::shift:   return "sh_";
        case Stage::tone:    return "tn_";
        case Stage::level:   return "lv_";
    }
    return "";
}

const char* stageName (Stage s)
{
    switch (s)
    {
        case Stage::denoise: return "デノイズ";
        case Stage::shift:   return "ボイチェン";
        case Stage::tone:    return "トーン";
        case Stage::level:   return "レベル";
    }
    return "";
}

const char* keys::stageOn (Stage s)
{
    switch (s)
    {
        case Stage::denoise: return "dn_on";
        case Stage::shift:   return "sh_on";
        case Stage::tone:    return "tn_on";
        case Stage::level:   return "lv_on";
    }
    return "";
}

bool isMerged (Stage s, int index)
{
    switch (s)
    {
        case Stage::denoise: return index == static_cast<int> (denoise::P::bypass) || index == static_cast<int> (denoise::P::inputChannel);
        case Stage::shift:   return index == static_cast<int> (shift::P::inputChannel);
        case Stage::tone:    return index == static_cast<int> (tone::P::bypass) || index == static_cast<int> (tone::P::inputChannel);
        case Stage::level:   return index == static_cast<int> (level::P::bypass) || index == static_cast<int> (level::P::inputChannel);
    }
    return false;
}

Values::Values()
    : sh (shift::defaultValues()), tn (tone::defaultValues()), lv (level::defaultValues())
{
    syncBypass();
}

void Values::syncBypass()
{
    dn.set (denoise::P::bypass, on[0] ? 0.0f : 1.0f);
    tn[static_cast<size_t> (tone::P::bypass)] = on[2] ? 0.0f : 1.0f;
    lv[static_cast<size_t> (level::P::bypass)] = on[3] ? 0.0f : 1.0f;
    // 入力チャンネルは One の入口で選ぶ。段には 1 チャンネルだけを渡すので、どの段も 1ch にしておく
    dn.set (denoise::P::inputChannel, 1.0f);
    sh[static_cast<size_t> (shift::P::inputChannel)] = static_cast<float> (shift::InputChannel::ch1);
    tn[static_cast<size_t> (tone::P::inputChannel)] = static_cast<float> (tone::InputChannel::ch1);
    lv[static_cast<size_t> (level::P::inputChannel)] = static_cast<float> (level::InputChannel::ch1);
}

namespace
{
// 段の表を 1 つの形で歩く
struct Row
{
    int index;
    const char* key;
    const char* name;
    float minValue, maxValue, defaultValue;
};

template <typename F>
void forEachRow (Stage s, F&& f)
{
    switch (s)
    {
        case Stage::denoise:
            for (const auto& p : denoise::paramSpecs())
                f (Row { static_cast<int> (p.id), p.key, p.name, p.minValue, p.maxValue, p.defaultValue });
            break;
        case Stage::shift:
            for (const auto& p : shift::paramTable())
                f (Row { static_cast<int> (p.id), p.key, p.name, p.minValue, p.maxValue, p.defaultValue });
            break;
        case Stage::tone:
            for (const auto& p : tone::paramTable())
                f (Row { static_cast<int> (p.id), p.key, p.name, p.minValue, p.maxValue, p.defaultValue });
            break;
        case Stage::level:
            for (const auto& p : level::paramTable())
                f (Row { static_cast<int> (p.id), p.key, p.name, p.minValue, p.maxValue, p.defaultValue });
            break;
    }
}

float* slot (Values& v, Stage s, int index)
{
    switch (s)
    {
        case Stage::denoise: return &v.dn.v[static_cast<size_t> (index)];
        case Stage::shift:   return &v.sh[static_cast<size_t> (index)];
        case Stage::tone:    return &v.tn[static_cast<size_t> (index)];
        case Stage::level:   return &v.lv[static_cast<size_t> (index)];
    }
    return nullptr;
}

constexpr Stage kStages[] { Stage::denoise, Stage::shift, Stage::tone, Stage::level };
} // namespace

bool setByKey (Values& v, const std::string& key, float value, std::string& error)
{
    auto outOfRange = [&] (float lo, float hi)
    {
        std::ostringstream s;
        s << "範囲の外の値: " << key << "=" << value << "（" << lo << "〜" << hi << "）";
        error = s.str();
        return false;
    };
    if (key == keys::bypass)
    {
        if (value < 0.0f || value > 1.0f)
            return outOfRange (0, 1);
        v.bypass = value >= 0.5f;
        return true;
    }
    if (key == keys::inputChannel)
    {
        if (value < 0.0f || value > 3.0f)
            return outOfRange (0, 3);
        v.inputChannel = static_cast<int> (value + 0.5f);
        return true;
    }
    if (key == keys::gateLookahead)
    {
        if (value < 0.0f || value > 1.0f)
            return outOfRange (0, 1);
        v.gateLookahead = value >= 0.5f;
        return true;
    }
    for (int i = 0; i < kNumStages; ++i)
        if (key == keys::stageOn (kStages[i]))
        {
            if (value < 0.0f || value > 1.0f)
                return outOfRange (0, 1);
            v.on[static_cast<size_t> (i)] = value >= 0.5f;
            v.syncBypass();
            return true;
        }
    for (const auto s : kStages)
    {
        const std::string prefix = stagePrefix (s);
        if (key.compare (0, prefix.size(), prefix) != 0)
            continue;
        const auto rest = key.substr (prefix.size());
        bool found = false, ok = false;
        forEachRow (s, [&] (const Row& r)
        {
            if (found || rest != r.key || isMerged (s, r.index))
                return;
            found = true;
            if (value < r.minValue || value > r.maxValue)
            {
                outOfRange (r.minValue, r.maxValue);
                return;
            }
            *slot (v, s, r.index) = value;
            ok = true;
        });
        if (found)
            return ok;
    }
    error = "知らないパラメータ: " + key + "（--list で一覧）";
    return false;
}

std::vector<KeyInfo> listKeys()
{
    std::vector<KeyInfo> out;
    out.push_back ({ keys::bypass, "バイパス（全体）", "[0 .. 1]  初期値 0" });
    out.push_back ({ keys::inputChannel, "入力チャンネル", "[0 .. 3]  初期値 0  {0:自動, 1:1ch, 2:2ch, 3:平均}" });
    for (const auto s : kStages)
    {
        out.push_back ({ keys::stageOn (s), std::string (stageName (s)) + ": オン", "[0 .. 1]  初期値 1" });
        forEachRow (s, [&] (const Row& r)
        {
            if (isMerged (s, r.index))
                return;
            std::ostringstream d;
            d << "[" << r.minValue << " .. " << r.maxValue << "]  初期値 " << r.defaultValue;
            out.push_back ({ std::string (stagePrefix (s)) + r.key, std::string (stageName (s)) + ": " + r.name, d.str() });
        });
        if (s == Stage::level)
            out.push_back ({ keys::gateLookahead, std::string (stageName (s)) + ": ゲートの先読み（処理ツールだけ。回帰テスト用）", "[0 .. 1]  初期値 1" });
    }
    return out;
}

} // namespace vcab::one
