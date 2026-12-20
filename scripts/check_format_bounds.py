#!/usr/bin/env python3
"""Check production formatter bounds and Angband formatting extensions."""
from pathlib import Path
import json
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/format-bounds-check"

HARNESS = r'''
#include "format.h"
#include "support/utf8.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    char untouched = 'Z';
    assert(strnfmt(&untouched, 0, "") == 0);
    assert(untouched == 'Z');
    assert(strnfmt(NULL, 0, "%s", "ignored") == 0);
    assert(strnfmt(&untouched, 1, "ignored") == 0 && untouched == '\0');

    struct { char text[16]; char sentinel[16]; } guarded;
    const char *formats[] = {"%2048d", "%2048u", "%2048x", "%2048c",
        "%2048p", "%.2048f"};
    for (unsigned i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
    {
        memset(&guarded, 'Z', sizeof(guarded));
        size_t length;
        if (i == 4) length = strnfmt(guarded.text, sizeof(guarded.text), formats[i], &guarded);
        else if (i == 5) length = strnfmt(guarded.text, sizeof(guarded.text), formats[i], 1.0);
        else if (i == 1 || i == 2) length = strnfmt(guarded.text, sizeof(guarded.text), formats[i], 1u);
        else length = strnfmt(guarded.text, sizeof(guarded.text), formats[i], 1);
        assert(length == sizeof(guarded.text) - 1);
        assert(guarded.text[length] == '\0');
        for (unsigned j = 0; j < sizeof(guarded.sentinel); j++)
            assert(guarded.sentinel[j] == 'Z');
    }

    char output[80];
    strnfmt_lang(output, sizeof(output), "fr", "De %s à %s, de %s à %s",
        "le pont", "le loup", "les portes", "les forges");
    assert(!strcmp(output, "Du pont au loup, des portes aux forges"));
    strnfmt_lang(output, sizeof(output), "fr", "À %s et à %s, de %s et de %s",
        "les armes", "l’archer", "la reine", "l’ombre");
    assert(!strcmp(output, "Aux armes et à l’archer, de la reine et de l’ombre"));
    strnfmt_lang(output, sizeof(output), "fr", "De %s, de %s, de %s",
        "Angband", "Éol", "une épée");
    assert(!strcmp(output, "D’Angband, d’Éol, d’une épée"));
    strnfmt_lang(output, sizeof(output), "fr", "Garde %s : %s", "le pont", "de le loup");
    assert(!strcmp(output, "Garde le pont : de le loup"));
    strnfmt_lang(output, sizeof(output), "fr", "%^s vous mord%s", "l’araignée", "!!");
    assert(!strcmp(output, "L’araignée vous mord !!"));
    strnfmt_lang(output, sizeof(output), "fr", "Vous touchez %s%s", "le loup", ".");
    assert(!strcmp(output, "Vous touchez le loup."));
    assert(strnfmt_lang(output, 6, "fr", "de %s", "Éol") == 4);
    assert(!strcmp(output, "d’"));
    strnfmt(output, sizeof(output), "de %s", "le loup");
    assert(!strcmp(output, "de le loup"));
    strnfmt_lang(output, sizeof(output), "es", "%^s huye de %s y golpea a %s.",
        "la araña", "el lobo", "el arquero orco");
    assert(!strcmp(output, "La araña huye del lobo y golpea al arquero orco."));
    strnfmt_lang(output, sizeof(output), "es", "%s %s.", "Tu hacha alcanza a", "el trol");
    assert(!strcmp(output, "Tu hacha alcanza al trol."));
    strnfmt_lang(output, sizeof(output), "es", "A %s, de %s, a %s, de %s.",
        "el norte", "la araña", "un lobo", "El Dorado");
    assert(!strcmp(output, "Al norte, de la araña, a un lobo, de El Dorado."));
    strnfmt_lang(output, sizeof(output), "es", "Busca %s donde %s: %s",
        "el arco", "el orco", "a el lobo");
    assert(!strcmp(output, "Busca el arco donde el orco: a el lobo"));
    strnfmt_lang(output, sizeof(output), "en", "a %s", "el lobo");
    assert(!strcmp(output, "a el lobo"));
    strnfmt(output, sizeof(output), "de %s", "el lobo");
    assert(!strcmp(output, "de el lobo"));
    assert(strnfmt_lang(output, 6, "es", "de %s", "el árbol") == 4);
    assert(!strcmp(output, "del "));
    strnfmt_lang(output, sizeof(output), "es", "¿A %s?", "el oeste");
    assert(!strcmp(output, "¿Al oeste?"));
    strnfmt_lang(output, sizeof(output), "es", "Golpeas a %s%s", "el lobo", "!!");
    assert(!strcmp(output, "¡Golpeas al lobo!!"));
    strnfmt_lang(output, sizeof(output), "es", "¡%s%s", "Golpeas", "!");
    assert(!strcmp(output, "¡Golpeas!"));
    strnfmt_lang(output, sizeof(output), "es", "%^s te muerde%s", "la araña", "...");
    assert(!strcmp(output, "La araña te muerde..."));
    strnfmt_lang(output, 5, "es", "Sol%s", "!");
    assert(!strcmp(output, "Sol!"));
    /* A short screen can move a long lesson beneath its heading into one
     * scrolling document. Do not lose any bytes beyond the first 1 KiB. */
    char lesson[4096] = "한", document[4352];
    for (int i = 0; i < 510; ++i) strcat(lesson, "説明");
    strcat(lesson, "검");
    size_t written = strnfmt(document, sizeof(document), "%s\n%s을(를) 확인", "제목", lesson);
    assert(written == strlen("제목\n") + strlen(lesson) + strlen("을 확인"));
    assert(strstr(document, lesson) && strstr(document, "검을 확인"));
    assert(strnfmt(document, sizeof(document), "%^s", lesson) == strlen(lesson));
    assert(!strcmp(document, lesson));
    assert(strnfmt(document, sizeof(document), "%-8s", lesson) == strlen(lesson));
    assert(!strcmp(document, lesson));
    assert(strnfmt(output, 4, "%s", "ёж") == 2 && !strcmp(output, "ё"));
    assert(strnfmt(output, 5, "中文") == 3 && !strcmp(output, "中"));
    assert(strnfmt(output, 5, "a%s", "🌿") == 1 && !strcmp(output, "a"));
    strnfmt(output, sizeof(output), "[%-5.3s] %.*s!", "ёж", 5, "中文");
    assert(!strcmp(output, "[ё   ] 中!"));
    char tight[] = "Işık";
    utf8_turkish_initial_case(tight, sizeof(tight), false);
    assert(strcmp(tight, "Işık") == 0);
    strcpy(output, "ışık");
    utf8_turkish_initial_case(output, sizeof(output), true);
    assert(strcmp(output, "Işık") == 0);
    utf8_turkish_initial_case(output, sizeof(output), false);
    assert(strcmp(output, "ışık") == 0);
    strcpy(output, "inci");
    utf8_turkish_initial_case(output, sizeof(output), true);
    assert(strcmp(output, "İnci") == 0);
    utf8_turkish_initial_case(output, sizeof(output), false);
    assert(strcmp(output, "inci") == 0);
    size_t count = 0;
    strnfmt(output, sizeof(output), "%^s %.*s %+d %lu %% %n",
        "  dragon", 3, "flight", -4, 1234567890ul, &count);
    assert(strcmp(output, "  Dragon fli -4 1234567890 % ") == 0);
    assert(count == strlen(output));
    strnfcat(output, sizeof(output), &count, "%s", "tail");
    assert(strcmp(output, "  Dragon fli -4 1234567890 % tail") == 0);
    assert(count == strlen(output));
    strnfmt(output, sizeof(output), "%^s %^s %^s %s", "  орк", "ярость", "ёж", "волк");
    assert(strcmp(output, "  Орк Ярость Ёж волк") == 0);
    strnfmt(output, sizeof(output), "%^s %^s %^s", "Моргот", "жар", "影");
    assert(strcmp(output, "Моргот Жар 影") == 0);
    strnfmt(output, sizeof(output), "%^s %^s %^s %^s %^s", "ґанок", "є", "і", "їжак", "ѝ");
    assert(strcmp(output, "Ґанок Є І Їжак Ѝ") == 0);
    strnfmt(output, sizeof(output), "%^s %^s %^s %^s %^s %^s", "  červ", "řeka", "žár", "úder", "šachta", "ďas");
    assert(strcmp(output, "  Červ Řeka Žár Úder Šachta Ďas") == 0);
    strnfmt(output, sizeof(output), "%^s %^s %^s %^s %^s %^s", "ø", "ł", "ț", "ő", "ÿ", "ß");
    assert(strcmp(output, "Ø Ł Ț Ő Ÿ ß") == 0);
    strnfmt(output, sizeof(output), "%^s이(가) %s을(를) 공격합니다.", "오르크", "늑대");
    assert(!strcmp(output, "오르크가 늑대를 공격합니다."));
    strnfmt(output, sizeof(output), "%s은(는) %s와(과) %s(으)로", "활", "검", "길");
    assert(!strcmp(output, "활은 검과 길로"));
    strnfmt(output, sizeof(output), "%s은(는) %s과(와) %s(으)로", "노래", "도끼", "방패");
    assert(!strcmp(output, "노래는 도끼와 방패로"));
    strnfmt(output, sizeof(output), "'%s'(이)라고 [%s]을(를) %s이(가)", "불굴", "B", "검 (+1) [2] {a}");
    assert(!strcmp(output, "'불굴'이라고 [B]를 검 (+1) [2] {a}이"));
    strnfmt(output, sizeof(output), "%s을(를) %d(으)로, %d(으)로 %d이(가)",
        "강화 도끼 (+1,2d6)", 7, 6, 2);
    assert(!strcmp(output, "강화 도끼 (+1,2d6)를 7로, 6으로 2가"));
    strnfmt(output, sizeof(output), "%s", "서명: 이(가) %s을(를)");
    assert(!strcmp(output, "서명: 이(가) %s을(를)"));
    strnfmt(output, 6, "%s을(를)", "검");
    assert(!strcmp(output, "검"));
    /* All 11,172 precomposed Hangul syllables, including the ㄹ exception. */
    for (unsigned cp = 0xac00; cp <= 0xd7a3; ++cp) {
        char word[] = { (char)(0xe0 | cp >> 12), (char)(0x80 | (cp >> 6 & 63)),
            (char)(0x80 | (cp & 63)), 0 };
        unsigned final = (cp - 0xac00) % 28;
        strnfmt(output, sizeof(output), "%s(으)로", word);
        assert(!strcmp(output + 3, !final || final == 8 ? "로" : "으로"));
        strnfmt(output, sizeof(output), "%s이(가)", word);
        assert(!strcmp(output + 3, final ? "이" : "가"));
    }
    /* KOREAN_CATALOGUE */
    puts("Formatter zero-capacity, wide numeric fields, canaries, extensions and append: PASS");
    return 0;
}
'''


def korean_catalogue_checks():
    """Exercise the actual printf translations with three different endings.

    Story slots such as {SITE} are exercised by the archived-clue test.
    """
    pack = json.loads((ROOT / "lib/help/ui.ko.json").read_bytes())
    forms = {"이(가)": ("가", "이", "이"), "을(를)": ("를", "을", "을"),
             "은(는)": ("는", "은", "은"), "과(와)": ("와", "과", "과"),
             "와(과)": ("와", "과", "과"), "(으)로": ("로", "로", "으로"),
             "(이)라": ("라", "이라", "이라")}
    marker = "|".join(re.escape(s) for s in forms)
    printf = re.compile(r"%(\^?s|l?d|1d|c)([’”'\"\])」]*)(?:" + f"({marker}))?")
    lines = ["char full[4096];"]
    count = 0
    for group in ("strings", "messages", "effects", "narrative", "emberfall"):
        for value in pack[group].values():
            if not re.search(marker, value):
                continue
            if "%" not in value and re.search(r"\{\w+\}(?:" + marker + ")", value):
                continue
            assert "%" in value, (group, value)
            for idx, (name, number) in enumerate((("도끼", 2), ("길", 7), ("검", 6))):
                args = []

                def replace(match):
                    field, close, pair = match.groups()
                    if field.endswith("s"):
                        args.append(json.dumps(name, ensure_ascii=False))
                        rendered = name
                    elif field == "c":
                        args.append("'B'")
                        rendered = "B"
                    else:
                        args.append(str(number) + ("L" if field == "ld" else ""))
                        rendered = str(number)
                    return rendered + close + (forms[pair][idx] if pair else "")

                expected = printf.sub(replace, value)
                assert "%" not in expected and not re.search(marker, expected), (group, value)
                fmt = json.dumps(value, ensure_ascii=False)
                lines.append(f"strnfmt(full, sizeof(full), {fmt}, {', '.join(args)});")
                lines.append(f"assert(!strcmp(full, {json.dumps(expected, ensure_ascii=False)}));")
                count += 1
    assert count > 0
    lines.append(f'puts("Korean field agreement: {count} catalogue cases PASS");')
    return "\n".join(lines)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS.replace("/* KOREAN_CATALOGUE */", korean_catalogue_checks()),
                      encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join(["C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-std=c17", "-Wall", "-Wextra",
                    "-fstack-protector-all", "@CMakeFiles/sil-more.dir/includes_C.rsp",
                    str(source), str(ROOT / "src/format.c"), "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    subprocess.run([str(exe)], env=env, check=True, timeout=15)


if __name__ == "__main__":
    main()
