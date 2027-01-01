# VcabOne の回帰テスト（11 章）: vcabone_render の出力と、単体 4 つの処理ツールを順に通した出力を、ビットまで比べる。
#
# 使い方:
#   python singles_chain.py --one <vcabone_render.exe> --dn <vcabdn_render.exe> --sh <vcabsh_render.exe>
#                           --tn <vcabtn_render.exe> --lv <vcablv_render.exe> --in <声.wav> --work <作業フォルダ>
#   （--case 名前 で 1 つだけ。--list で組み合わせの一覧）
#
# 比べ方:
#   - 入力の後ろに 1 秒の無音を足した WAV（32 ビット浮動小数点）を作り、One と単体の両方に同じものを渡す。
#   - 単体: デノイズ → ボイチェン（--float。遅延の分だけ長く書き出す）→ トーン → レベル。塊はどれも 128。
#     段をオフにする組み合わせでは、デノイズ・トーン・レベルは各単体の bypass=1、ボイチェンは遅延の分だけ遅らせた入力。
#   - One: --align なし（全体の遅延の分だけ遅れた、プラグインと同じ時刻の出力）。
#   - 比べるのは、足した WAV の長さの分（両方とも、その範囲の出力は、その時刻までの入力だけで決まる）。
#   - 試聴（5.3）は、その段の単体の出力を、全体の遅延にそろえて遅らせたものと比べる。
# ボイチェンの途中のオン/オフは One にしかない（One の側で 10ms でつなぐ）ので、ここでは比べない。
import argparse
import os
import re
import subprocess
import sys

import numpy as np
import soundfile as sf

BLOCK = 128

# 組み合わせ: 名前 → (One のキーの指定, 途中で変える指定 [(秒, キー, 値)], 追加の指定)
# 途中の時刻は塊の頭にそろえる（48kHz で 5 秒 = 240000 = 128 × 1875）。単体ごとに時刻の丸め方が違うため
CASES = {
    'default': ({}, [], {}),
    'dn_off': ({'dn_on': 0}, [], {}),
    'sh_off': ({'sh_on': 0}, [], {}),
    'tn_off': ({'tn_on': 0}, [], {}),
    'lv_off': ({'lv_on': 0}, [], {}),
    'all_off': ({'dn_on': 0, 'sh_on': 0, 'tn_on': 0, 'lv_on': 0}, [], {}),
    'switch': ({}, [(5.0, 'dn_on', 0), (5.0, 'tn_on', 0), (5.0, 'lv_on', 0), (10.0, 'dn_on', 1), (10.0, 'tn_on', 1), (10.0, 'lv_on', 1)], {}),
    'settings': ({'dn_max_reduction': 12, 'dn_strength': 9, 'dn_tonal_on': 0,
                  'sh_pitch': 7, 'sh_formant': 3, 'sh_warp_mode': 0, 'sh_pitch_min': 60, 'sh_eq_f0': 3,
                  'tn_mid_gain': 4, 'tn_low_cut_freq': 120, 'tn_deess_max_cut': 9,
                  'lv_comp_ratio': 4, 'lv_gain': 3, 'lv_reverb_on': 1, 'lv_gate_threshold': -50}, [], {}),
    'set_at': ({}, [(5.0, 'sh_pitch', 5), (5.0, 'tn_high_gain', 3), (10.0, 'dn_release', 300), (10.0, 'lv_limiter_ceiling', -6)], {}),
    'sh_curve': ({'sh_vp_count': 3, 'sh_vp_hz3': 200, 'sh_vp_st2': 4, 'sh_vp_st3': 6, 'sh_vf_st1': -3, 'sh_vf_st2': 3}, [], {}),  # ボイチェンの高さに応じた可変（単体 1.3.0）
    'ahead_off': ({'lv_limiter_lookahead': 0, 'lv_gain': 12}, [], {}),  # リミッターの先読みなし（単体のレベル 1.2.0）
    'ahead_switch': ({'lv_gain': 12}, [(5.0, 'lv_limiter_lookahead', 0), (10.0, 'lv_limiter_lookahead', 1)], {}),
    'sh_zero': ({'sh_latency_mode': 1}, [], {}),  # ボイチェンの遅延 0（単体 1.4.0）
    'sh_zero_set': ({'sh_latency_mode': 1, 'sh_f2_delta': 3, 'sh_uf3_delta': -3, 'sh_eq_f0': 3, 'lv_limiter_lookahead': 0}, [], {}),
    'sh_zero_off': ({'sh_latency_mode': 1, 'sh_on': 0}, [], {}),
    'sh_zero_switch': ({}, [(5.0, 'sh_latency_mode', 1), (10.0, 'sh_latency_mode', 0)], {}),
    'dn_listen_zero': ({'dn_noise_only': 1, 'sh_latency_mode': 1}, [], {}),
    'learn': ({'dn_noise_mode': 1}, [], {'learn': '0:3'}),
    'dn_listen': ({'dn_noise_only': 1}, [], {}),
    'tn_listen': ({}, [], {'tone_listen': True}),
    'dn_listen_ahead': ({'dn_noise_only': 1, 'lv_limiter_lookahead': 0}, [], {}),
    'tn_listen_ahead': ({'lv_limiter_lookahead': 0}, [], {'tone_listen': True}),
}

PREFIX = {'dn_': 'dn', 'sh_': 'sh', 'tn_': 'tn', 'lv_': 'lv'}


def split_keys(keys):
    """One のキーを段ごとの単体のキーに分ける。段のオン/オフは各単体の bypass に写す（ボイチェンは別に扱う）"""
    out = {'dn': {}, 'sh': {}, 'tn': {}, 'lv': {}}
    for k, v in keys.items():
        if k.endswith('_on') and k[:3] in PREFIX and k[3:] == 'on':
            stage = PREFIX[k[:3]]
            if stage != 'sh':
                out[stage]['bypass'] = 0 if v else 1
            continue
        out[PREFIX[k[:3]]][k[3:]] = v
    return out


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode != 0:
        sys.exit(f'失敗: {" ".join(cmd)}\n{r.stdout}\n{r.stderr}')
    return r.stdout


def kv(d):
    return [f'{k}={v}' for k, v in d.items()]


def at_args(changes, stage):
    args = []
    for sec, key, val in changes:
        st = split_keys({key: val})[stage]
        for k, v in st.items():
            args += ['--set-at', str(sec), f'{k}={v}']
    return args


def delay(x, n, length):
    y = np.concatenate([np.zeros(n, dtype=np.float32), x])
    return y[:length]


def run_case(name, a, pad_path, length, fs):
    keys, changes, extra = CASES[name]
    work = os.path.join(a.work, name)
    os.makedirs(work, exist_ok=True)

    # One
    one_out = os.path.join(work, 'one.wav')
    # ゲートの先読みは One だけのもの（単体のレベルにはない）ので、外して比べる
    cmd = [a.one, '--in', pad_path, '--out', one_out, '--block', str(BLOCK), '--set', 'lv_gate_lookahead=0']
    for k, v in keys.items():
        cmd += ['--set', f'{k}={v}']
    for sec, k, v in changes:
        cmd += ['--set-at', str(sec), f'{k}={v}']
    if extra.get('learn'):
        cmd += ['--learn', extra['learn']]
    if extra.get('tone_listen'):
        cmd += ['--tone-listen']
    log = run(cmd)
    total_latency = int(re.search(r'遅延: (\d+)', log).group(1))
    one = sf.read(one_out, dtype='float32')[0][:length]

    st = split_keys(keys)
    sh_on = keys.get('sh_on', 1) != 0

    # デノイズ
    dn_out = os.path.join(work, 'dn.wav')
    cmd = [a.dn, '--in', pad_path, '--out', dn_out, '--block', str(BLOCK)]
    for x in kv(st['dn']):
        cmd += ['--set', x]
    cmd += at_args(changes, 'dn')
    if extra.get('learn'):
        cmd += ['--learn', extra['learn']]
    run(cmd)

    # ボイチェン
    sh_out = os.path.join(work, 'sh.wav')
    run([a.sh, dn_out, sh_out, '--block', str(BLOCK), '--float'] + kv(st['sh']) + at_args(changes, 'sh'))
    dn = sf.read(dn_out, dtype='float32')[0]

    # トーン → レベル。レベルの遅延（リミッターの先読み）を返す
    tn_out = os.path.join(work, 'tn.wav')
    lv_out = os.path.join(work, 'lv.wav')

    def tone_level(tn_input):
        run([a.tn, tn_input, tn_out, '--block', str(BLOCK)] + kv(st['tn']) + at_args(changes, 'tn')
            + (['--listen'] if extra.get('tone_listen') else []))
        out = run([a.lv, tn_out, lv_out, '--block', str(BLOCK)] + kv(st['lv']) + at_args(changes, 'lv'))
        return int(re.search(r'latency (\d+) samples', out).group(1))

    lv_latency = tone_level(sh_out)
    sh_latency = total_latency - lv_latency
    if not sh_on:
        # ボイチェンのオフは、遅延の分だけ遅らせた入力。遅延は全体からレベルの分を引いて求めるので、レベルを通した後にやり直す
        dry = os.path.join(work, 'sh_dry.wav')
        sf.write(dry, delay(dn, sh_latency, len(dn) + sh_latency), fs, subtype='FLOAT')
        tone_level(dry)
    tn = sf.read(tn_out, dtype='float32')[0]
    lv = sf.read(lv_out, dtype='float32')[0]

    if keys.get('dn_noise_only'):
        ref = delay(dn, total_latency, length)
    elif extra.get('tone_listen'):
        ref = delay(tn, lv_latency, length)
    else:
        ref = lv[:length]

    diff = np.abs(one.astype(np.float64) - ref.astype(np.float64))
    same = int(np.count_nonzero(diff == 0))
    ok = same == length and len(one) == length
    first = int(np.argmax(diff != 0)) if not ok else -1
    print(f'{name:10s} 遅延 {total_latency}（ボイチェン {sh_latency} ＋ レベル {lv_latency}）'
          f' {"一致" if ok else "不一致"}'
          + ('' if ok else f'  違う標本 {length - same} / {length}、最大の差 {diff.max():.3g}、最初は {first / fs:.4f} 秒'))
    return ok


def main():
    p = argparse.ArgumentParser()
    for k in ('one', 'dn', 'sh', 'tn', 'lv', 'in', 'work'):
        p.add_argument('--' + k)
    p.add_argument('--case', action='append')
    p.add_argument('--list', action='store_true')
    a = p.parse_args()
    if a.list:
        for n in CASES:
            print(n)
        return 0
    os.makedirs(a.work, exist_ok=True)

    x, fs = sf.read(getattr(a, 'in'), dtype='float32', always_2d=True)
    x = x[:, 0]
    padded = np.concatenate([x, np.zeros(int(fs), dtype=np.float32)])
    pad_path = os.path.join(a.work, 'input_padded.wav')
    sf.write(pad_path, padded, fs, subtype='FLOAT')

    names = a.case or list(CASES)
    results = [run_case(n, a, pad_path, len(padded), fs) for n in names]
    print(f'{sum(results)} / {len(results)} 件一致')
    return 0 if all(results) else 1


if __name__ == '__main__':
    sys.exit(main())
