/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin IME
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rank UTF-8 words through the public libime language model API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <libime/core/languagemodel.h>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: liberpy-score MODEL < words.txt\n";
        return 1;
    }

    try
    {
        libime::LanguageModel model(argv[1]);
        std::string word;

        std::cin.tie(nullptr);
        std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
        while (std::getline(std::cin, word))
        {
            std::cout << (model.index(word) != model.unknown()) << ' '
                      << model.singleWordScore(word) << '\n';
        }
        std::cout.flush();
        return std::cin.bad() || !std::cout;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
