#!/usr/bin/env python3
#
# PROJECT:     LiberNT Simplified Chinese Pinyin IME
# LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
# PURPOSE:     Generate compact binary Pinyin dictionary (liberpy.dat)
# COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
#
import argparse
import hashlib
import math
from pathlib import Path
import struct
import subprocess
import tempfile

DICT_SHA256 = "2a3d0ae1f66567b9b61c7f348da090394374a7140ed7a601b12a6fca5ee575cc"
MODEL_SHA256 = "6befd99fc39dc4eb8ba4410d24109fe73b94ee4655fa252ba739cbc308e349a7"
OUTPUT_SHA256 = "fe4f104b9c2deccd71092de8f6ce5ecd153593547e540edee21ceba5ab4e13cc"

VALID_SYLLABLES = {
    "a", "ai", "an", "ang", "ao",
    "ba", "bai", "ban", "bang", "bao", "bei", "ben", "beng", "bi", "bian", "biao", "bie", "bin", "bing", "bo", "bu",
    "ca", "cai", "can", "cang", "cao", "ce", "cen", "ceng", "cha", "chai", "chan", "chang", "chao", "che", "chen", "cheng", "chi", "chong", "chou", "chu", "chua", "chuai", "chuan", "chuang", "chui", "chun", "chuo", "ci", "cong", "cou", "cu", "cuan", "cui", "cun", "cuo",
    "da", "dai", "dan", "dang", "dao", "de", "dei", "den", "deng", "di", "dia", "dian", "diao", "die", "ding", "diu", "dong", "dou", "du", "duan", "dui", "dun", "duo",
    "e", "ei", "en", "eng", "er",
    "fa", "fan", "fang", "fei", "fen", "feng", "fiao", "fo", "fou", "fu",
    "ga", "gai", "gan", "gang", "gao", "ge", "gei", "gen", "geng", "gong", "gou", "gu", "gua", "guai", "guan", "guang", "gui", "gun", "guo",
    "ha", "hai", "han", "hang", "hao", "he", "hei", "hen", "heng", "hong", "hou", "hu", "hua", "huai", "huan", "huang", "hui", "hun", "huo",
    "ji", "jia", "jian", "jiang", "jiao", "jie", "jin", "jing", "jiong", "jiu", "ju", "juan", "jue", "jun",
    "ka", "kai", "kan", "kang", "kao", "ke", "kei", "ken", "keng", "kong", "kou", "ku", "kua", "kuai", "kuan", "kuang", "kui", "kun", "kuo",
    "la", "lai", "lan", "lang", "lao", "le", "lei", "leng", "li", "lia", "lian", "liang", "liao", "lie", "lin", "ling", "liu", "lo", "long", "lou", "lu", "luan", "lue", "lun", "luo", "lv", "lve",
    "ma", "mai", "man", "mang", "mao", "me", "mei", "men", "meng", "mi", "mian", "miao", "mie", "min", "ming", "miu", "mo", "mou", "mu",
    "na", "nai", "nan", "nang", "nao", "ne", "nei", "nen", "neng", "ni", "nian", "niang", "niao", "nie", "nin", "ning", "niu", "nong", "nou", "nu", "nuan", "nue", "nun", "nuo", "nv", "nve",
    "o", "ou",
    "pa", "pai", "pan", "pang", "pao", "pei", "pen", "peng", "pi", "pian", "piao", "pie", "pin", "ping", "po", "pou", "pu",
    "qi", "qia", "qian", "qiang", "qiao", "qie", "qin", "qing", "qiong", "qiu", "qu", "quan", "que", "qun",
    "ran", "rang", "rao", "re", "ren", "reng", "ri", "rong", "rou", "ru", "rua", "ruan", "rui", "run", "ruo",
    "sa", "sai", "san", "sang", "sao", "se", "sen", "seng", "sha", "shai", "shan", "shang", "shao", "she", "shei", "shen", "sheng", "shi", "shou", "shu", "shua", "shuai", "shuan", "shuang", "shui", "shun", "shuo", "si", "song", "sou", "su", "suan", "sui", "sun", "suo",
    "ta", "tai", "tan", "tang", "tao", "te", "tei", "teng", "ti", "tian", "tiao", "tie", "ting", "tong", "tou", "tu", "tuan", "tui", "tun", "tuo",
    "wa", "wai", "wan", "wang", "wei", "wen", "weng", "wo", "wu",
    "xi", "xia", "xian", "xiang", "xiao", "xie", "xin", "xing", "xiong", "xiu", "xu", "xuan", "xue", "xun",
    "ya", "yan", "yang", "yao", "ye", "yi", "yin", "ying", "yo", "yong", "you", "yu", "yuan", "yue", "yun",
    "za", "zai", "zan", "zang", "zao", "ze", "zei", "zen", "zeng", "zha", "zhai", "zhan", "zhang", "zhao", "zhe", "zhei", "zhen", "zheng", "zhi", "zhong", "zhou", "zhu", "zhua", "zhuai", "zhuan", "zhuang", "zhui", "zhun", "zhuo", "zi", "zong", "zou", "zu", "zuan", "zui", "zun", "zuo",
}

COMMON_BOOST = {
    "你好": 5.5, "您好": 4.5, "谢谢": 5.0, "再见": 4.5, "请问": 4.0, "对不起": 4.5, "没关系": 4.0,
    "欢迎": 4.5, "欢迎使用": 5.0, "世界": 4.0, "你好世界": 4.5,
    "中国": 5.0, "中文": 5.0, "简体中文": 5.0, "繁体中文": 4.0, "北京": 4.0, "上海": 4.0,
    "龙芯": 6.0, "龙芯中科": 5.0, "龙架构": 5.0,
    "输入法": 5.5, "拼音": 5.0, "拼音输入法": 5.5, "打字": 4.5, "候选词": 4.0,
    "操作系统": 5.5, "系统": 4.5, "电脑": 5.0, "计算机": 4.0, "桌面": 4.5, "菜单": 4.5,
    "开始菜单": 4.5, "任务栏": 4.5, "窗口": 4.0, "文件": 4.5, "文件夹": 4.5, "目录": 4.0,
    "记事本": 5.5, "终端": 4.5, "命令行": 4.5, "控制台": 4.0, "控制面板": 4.5, "设置": 4.5,
    "浏览器": 4.5, "资源管理器": 4.5, "任务管理器": 4.5, "计算器": 4.5, "画图": 4.0,
    "网络": 4.5, "连接": 4.0, "下载": 4.5, "安装": 4.5, "卸载": 4.0, "更新": 4.0, "升级": 4.0,
    "打开": 4.5, "关闭": 4.5, "保存": 4.5, "另存为": 4.0, "新建": 4.5, "删除": 4.5, "重命名": 4.0,
    "复制": 4.5, "粘贴": 4.5, "剪切": 4.0, "撤销": 4.0, "全选": 4.0, "查找": 4.0, "替换": 4.0,
    "确定": 4.5, "取消": 4.5, "应用": 4.0, "帮助": 4.0, "关于": 4.0, "退出": 4.5, "重启": 4.5, "关机": 4.5,
    "键盘": 4.5, "鼠标": 4.5, "屏幕": 4.0, "显示器": 4.0, "字体": 4.5, "语言": 4.5, "区域": 4.0,
    "时间": 4.5, "日期": 4.5, "声音": 4.0, "音量": 4.0, "磁盘": 4.5, "硬盘": 4.5, "内存": 4.5, "处理器": 4.5,
    "内核": 4.5, "驱动": 4.5, "程序": 4.5, "软件": 4.5, "硬件": 4.5, "原生": 4.5, "虚拟机": 4.5,
    "测试": 5.0, "正常": 4.5, "成功": 4.5, "失败": 4.0, "完成": 4.5, "运行": 4.5, "启动": 4.5,
    "流畅": 4.5, "速度": 4.0, "性能": 4.0, "稳定": 4.0, "兼容": 4.0, "支持": 4.5, "可用": 4.0,
    "用户": 4.5, "密码": 4.5, "管理员": 4.5, "权限": 4.0, "安全": 4.0,
    "我是": 4.5, "我们": 4.5, "你们": 4.5, "他们": 4.5, "这个": 4.5, "那个": 4.5, "什么": 4.5,
    "怎么": 4.5, "为什么": 4.5, "可以": 4.5, "没有": 4.5, "不是": 4.5, "就是": 4.5, "已经": 4.5,
    "现在": 4.5, "今天": 4.5, "明天": 4.5, "昨天": 4.0, "大家": 4.5, "朋友": 4.0, "工作": 4.5,
    "学习": 4.5, "开发": 4.5, "代码": 4.5, "编程": 4.5, "编译": 4.5, "调试": 4.5, "项目": 4.5,
}

EXTRA_ENTRIES = [
    ("龙芯", "long'xin"),
    ("龙架构", "long'jia'gou"),
    ("龙芯中科", "long'xin'zhong'ke"),
    ("简体中文", "jian'ti'zhong'wen"),
    ("繁体中文", "fan'ti'zhong'wen"),
    ("拼音输入法", "pin'yin'shu'ru'fa"),
    ("欢迎使用", "huan'ying'shi'yong"),
    ("你好世界", "ni'hao'shi'jie"),
    ("开始菜单", "kai'shi'cai'dan"),
    ("资源管理器", "zi'yuan'guan'li'qi"),
    ("任务管理器", "ren'wu'guan'li'qi"),
    ("任务栏", "ren'wu'lan"),
    ("记事本", "ji'shi'ben"),
    ("控制面板", "kong'zhi'mian'ban"),
    ("命令行", "ming'ling'hang"),
    ("候选词", "hou'xuan'ci"),
    ("虚拟机", "xu'ni'ji"),
]


def gb2312_tier(ch: str) -> int:
    """Return 2 for GB2312 Level-1 common Simplified Chinese, 1 for Level-2, 0 otherwise."""
    try:
        b = ch.encode("gb2312")
        if len(b) == 2:
            lead = b[0]
            if 0xB0 <= lead <= 0xD7:
                return 2
            if 0xD8 <= lead <= 0xF7:
                return 1
    except UnicodeEncodeError:
        pass
    return 0


def is_cjk(word: str) -> bool:
    return bool(word) and all(0x4E00 <= ord(c) <= 0x9FFF for c in word)


def check_digest(path, expected):
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    if digest != expected:
        raise ValueError(f"Unexpected SHA-256 for {path}: {digest}")


def read_words(dump):
    with dump.open(encoding="utf-8") as stream:
        for line in stream:
            word, pinyin, score = line.split()
            if not is_cjk(word) or len(word) > 6:
                continue
            syllables = pinyin.lower().split("'")
            if len(syllables) != len(word):
                continue
            if not all(s.isascii() and s.isalpha() for s in syllables):
                continue
            if len("".join(syllables)) <= 32:
                yield word, syllables, float(score)


def score_words(args, dump):
    words = {word for word, _, _ in read_words(dump)}
    words.update(word for word, _ in EXTRA_ENTRIES)
    words = sorted(words)
    result = subprocess.run(
        [args.scorer.resolve(), args.model.resolve()], input="\n".join(words) + "\n",
        encoding="utf-8", stdout=subprocess.PIPE, check=True)
    scores = {}
    for word, line in zip(words, result.stdout.splitlines(), strict=True):
        known, value = line.split()
        if known not in ("0", "1") or not math.isfinite(float(value)):
            raise ValueError(f"Invalid model output for {word}")
        scores[word] = (known == "1", float(value))
    return scores


def rank_words(dump, scores):
    single_by_py = {}
    phrase_candidates = []
    seen_phrase_pair = set()
    for word, syllables, pron_score in read_words(dump):
        compact = "".join(syllables)
        known, unigram = scores[word]
        boost = COMMON_BOOST.get(word, 0.0)
        if len(word) == 1:
            tier = gb2312_tier(word)
            if tier == 0 and not known:
                continue
            total = unigram + pron_score * 0.5 + (-1.5, 0.7, 2.4)[tier] + boost
            bucket = single_by_py.setdefault(compact, {})
            if word not in bucket or total > bucket[word]:
                bucket[word] = total
        else:
            if not boost and (not known or not all(gb2312_tier(c) for c in word)):
                continue
            if (compact, word) in seen_phrase_pair:
                continue
            seen_phrase_pair.add((compact, word))
            initials = "".join(s[0] for s in syllables)
            phrase_candidates.append((unigram + pron_score * 0.3 + boost, compact, initials, word))

    for word, pinyin in EXTRA_ENTRIES:
        syllables = pinyin.split("'")
        compact = "".join(syllables)
        if (compact, word) not in seen_phrase_pair:
            initials = "".join(s[0] for s in syllables)
            total = max(scores[word][1], -5.0) + COMMON_BOOST.get(word, 4.0)
            phrase_candidates.append((total, compact, initials, word))

    phrase_candidates.sort(key=lambda item: item[0], reverse=True)
    entries = {}
    for key, words in single_by_py.items():
        ranked = sorted(((score, w) for w, score in words.items()), reverse=True)
        entries[key] = [w for _, w in ranked[:64]]

    phrases = {}
    for score, key, _, word in phrase_candidates[:55000]:
        phrases.setdefault(key, []).append((score, word))
    for key, items in phrases.items():
        ranked = [w for _, w in sorted(items, reverse=True)]
        if key in entries:
            entries[key] = (entries[key] + ranked[:6])[:64]
        else:
            entries[key] = ranked[:12]

    initials = {}
    for score, _, key, word in phrase_candidates[:12000]:
        if len(key) <= 4 and key not in VALID_SYLLABLES and key not in entries:
            initials.setdefault(key, []).append((score, word))
    for key, items in initials.items():
        ranked = dict.fromkeys(w for _, w in sorted(items, reverse=True))
        entries[key] = list(ranked)[:9]
    return entries


def encode(entries):
    records = bytearray()
    keys = bytearray()
    values = bytearray()
    for key, words in sorted(entries.items()):
        value = "\t".join(words).encode("utf-16le")
        records.extend(struct.pack("<IIHH", len(keys), len(values), len(key), len(value) // 2))
        keys.extend(key.encode("ascii") + b"\0")
        values.extend(value + b"\0\0")
    keys.extend(bytes(-len(keys) % 4))
    key_offset = 32 + len(records)
    header = struct.pack("<4s7I", b"LBPY", 1, len(entries), 32, key_offset, len(keys),
                         key_offset + len(keys), len(values))
    return header + records + keys + values


def main():
    parser = argparse.ArgumentParser(description="Build a LiberPy V1 dictionary from local libime data")
    parser.add_argument("--dict", type=Path, required=True, help="Path to sc.dict")
    parser.add_argument("--model", type=Path, required=True, help="Path to zh_CN.lm")
    parser.add_argument("--scorer", type=Path, required=True, help="Path to liberpy-score")
    parser.add_argument("--output", type=Path, required=True, help="New output file")
    args = parser.parse_args()

    try:
        check_digest(args.dict, DICT_SHA256)
        check_digest(args.model, MODEL_SHA256)
        with tempfile.TemporaryDirectory() as directory:
            dump = Path(directory) / "dictionary.txt"
            subprocess.run(["libime_pinyindict", "-d", args.dict.resolve(), dump], check=True)
            scores = score_words(args, dump)
            entries = rank_words(dump, scores)
            payload = encode(entries)
        if hashlib.sha256(payload).hexdigest() != OUTPUT_SHA256:
            raise ValueError("Dictionary differs from the reference. Check the libime version.")
        with args.output.open("xb") as stream:
            stream.write(payload)
        print(f"{len(entries)} keys, {len(payload)} bytes, SHA-256 {OUTPUT_SHA256}")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
