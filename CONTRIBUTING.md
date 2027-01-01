# How To Contribute

> **English** | [中文](translations/zh-CN/CONTRIBUTING.md) | [Français](translations/fr-FR/CONTRIBUTING.md) | [Español](translations/es-ES/CONTRIBUTING.md) | [日本語](translations/ja-JP/CONTRIBUTING.md) | [العربية](translations/ar-MA/CONTRIBUTING.md) | [Українська](translations/uk-UA/CONTRIBUTING.md)

LiberNT welcomes bug reports, tests, fixes, new features and documentation. This page explains how to send your work. The engineering rules every change follows are in [AGENTS.md](AGENTS.md), and they apply to human contributors and AI tools alike.

- [What To Do?](#what-to-do)
- [How To Contribute?](#how-to-contribute)
- [Copyright and Licences](#copyright-and-licences)
- [Where To Start?](#where-to-start)

**Legal notice:** If you have seen proprietary Microsoft Windows source code, your contribution won't be accepted because of potential copyright violation. Before contributing, you must affirm that the following is true:
>I hereby swear that I have not used nor seen the source code to any version of the Windows operating system
>nor any Microsoft product that may be related to the proposed project that is under a license incompatible
>with contribution to LiberNT, including but not limited to the leaked Windows NT 3.5, NT 4 and 2000 source code
>and the Windows Research Kernel.

LiberNT is built clean-room: from the Windows SDK and WDK headers, Windows 11 public symbols, Microsoft documentation and black-box runs on Windows 11. See [Sources of truth](AGENTS.md#sources-of-truth) for what may and may not be used.

## What To Do?

### Report bugs

Report bugs in [Issues](https://github.com/LiberNT/LiberNT/issues). Give the architecture (amd64, i386, arm64 or riscv64), the build type, the commit you built and the steps that lead to the problem. A debug log from the serial port helps a lot.

### Fix bugs

Fix the underlying behavior, not the symptom, and make the smallest correct change. A fix counts only after a real boot or test run shows it working.

### Fix tests

Tests check LiberNT against Windows behavior. Many of them are not clean on Windows 11 either, so before changing LiberNT to satisfy a test, run the same test on Windows 11 and compare the results check by check. If Windows 11 fails a check too, the expectation is the bug. See [Testing against Windows 11](AGENTS.md#testing-against-windows-11).

### Test LiberNT

Run LiberNT in a virtual machine or on real hardware and report what breaks. Real hardware matters most for drivers: a virtual machine proves only that a driver installs and loads.

### Implement new things

Windows 11 is the compatibility reference. Before starting a larger piece of work, ask in [Issues](https://github.com/LiberNT/LiberNT/issues) or on [Discord](https://discord.gg/ETvp4kxHDZ) whether someone is already working on it.

### Write documentation

Guides and design notes go in [docs](docs/README.md), and the [Wiki](https://libernt.com/wiki/) shows them. Respect [clean room reverse engineering] practices, and write only what the source code, the documentation or a test run shows.

### Third-party code

Components synchronised with Wine are listed in [media/doc/WINESYNC.txt](media/doc/WINESYNC.txt), and other third-party code in [media/doc/3rd Party Files.txt](media/doc/3rd%20Party%20Files.txt). Keep LiberNT changes to that code under `#ifdef __LIBERNT__`, with the original code in the `#else` branch, so the next synchronisation keeps them.

## How To Contribute?

We recommend using English in issue reports and community discussions, to keep communication efficient. 建议在 Issue 报告和社区讨论中使用英语，以提高沟通效率。

### Pull Requests

Send your work as a [pull request] against the `master` branch. Pull requests let you tell others about changes you have pushed to a repository on GitHub. Once a pull request is opened, you can discuss and review the changes with the team and add follow-up commits before they are merged.

Before you open it:

- Build amd64, i386 and arm64, not only the architecture you work on.
- Boot or run the tests that cover your change, and say in the pull request what you ran.
- Put a table of those tests in the description, from runs of the same test binary: Windows 11, LiberNT before your change and LiberNT after it, each cell as `checks / failures`, for example `3 / 2`. "Before" must show the bug. Keep the Windows 11 column even when a test cannot run there, and write why in its cell, for example `n/a (host-native)`. A change to the code of a DLL needs at least one test with a Windows 11 result, because a test program can call the DLL there too; if that is not possible, write `No Windows 11 test: <reason>`.
- Keep architecture-specific code in the architecture layer. See [Architecture neutrality](AGENTS.md#architecture-neutrality).

A bot checks the title, the commit messages, the test table and the AI assistance section of every pull request, and requests changes until they follow these rules.

### Commit style

Our commit style is defined in a __[commit template]__. Use it as a reference or turn it on using `git config commit.template .gitmessage`. This will set this template as an initial commit message for the new commits in your local repository. The full rules are in [Changes and commits](AGENTS.md#changes-and-commits).

### Use of AI

You may use AI tools. End the pull request description with an **AI assistance** section that names the tools, the parts they helped with and how you tested them, or says `No AI tools were used.` AI-written code follows the same rules as any other code and is reviewed by a person.

### Rules and Recommendations

- *Use one identity and keep it.* Pick a name (your real name or a handle) and an e-mail address, and use the same pair for every commit and in your GitHub profile (in the [Name field here][GitHub Profile Settings]). We accept pseudonymous contributions, but not anonymous ones. If you ever need to change either, say so in your pull request so we can link the old and new identity.
  - The e-mail can be your GitHub `noreply` address, found in your GitHub [e-mail settings][GitHub Email Settings], or any address you control, such as `handle+github@yourprovider.example`. It does not need to receive mail: with a `noreply` address we contact you through your GitHub account. What matters is that it is yours and that you use the same one every time.
  - Handles in any script are welcome. If yours is not in Latin letters, consider adding a romanised form to your GitHub profile bio so others can find and mention you.
- *Ensure your contribution is properly described.* Include the relevant issue number if applicable.
- *Put only related changes.* It will make reviewing easier as the reviewer needs to recall less information about the existing source code that is changed.
- *Search for similar pull requests before submitting.* It may be that a similar pull request or issue was opened previously. Comment and review on that one instead.
- *Keep your contribution small and focused on the topic.* Resist the temptation to fix unrelated issues as you come across them; open an issue for them instead.
- *Respect our __[Coding Style]__.*
- *Do not be afraid to ask questions.* Ask the team on [Discord](https://discord.gg/ETvp4kxHDZ) or [Matrix](https://matrix.to/#/#libernt:matrix.org).

## Copyright and Licences

You keep the copyright on what you write. LiberNT has no copyright assignment and no contributor licence agreement.

- New files start with the header shown in [Code style](AGENTS.md#code-style), with your name or handle and your e-mail in the `COPYRIGHT` line and an SPDX licence identifier.
- When you make a major change to an existing file, you may add your own `COPYRIGHT` line under the existing ones.
- Never remove or change an existing copyright or licence notice, and never edit the licence texts in the top level directory.
- Keep the licence of the files you change. Code inherited from ReactOS keeps the licence stated in its header.
- Your `COPYRIGHT` line may carry your handle instead of your real name. The copyright stays with the person behind the handle.
- By submitting a contribution you state that you wrote it, or that you have the right to submit it under the licence of the files it changes. Never submit code you cannot attribute or whose origin you do not know.
- Never copy code whose licence is incompatible with the GNU GPL 3.0, and never copy GPL code from Linux.

See [CREDITS.md](CREDITS.md) for the people behind LiberNT and ReactOS.

## Where To Start?

- Look at the open [Issues](https://github.com/LiberNT/LiberNT/issues).
- Find a test that fails, compare it with Windows 11, and make it pass.
- Read the [Wiki](https://libernt.com/wiki/) for guides and design notes.
- Ask for help on [Discord](https://discord.gg/ETvp4kxHDZ) or [Matrix](https://matrix.to/#/#libernt:matrix.org).

  [clean room reverse engineering]:                              https://en.wikipedia.org/wiki/Clean_room_design
  [pull request]:                                                https://docs.github.com/en/pull-requests/collaborating-with-pull-requests/proposing-changes-to-your-work-with-pull-requests/about-pull-requests
  [GitHub Profile Settings]:                                     https://github.com/settings/profile
  [GitHub Email Settings]:                                       https://github.com/settings/emails
  [Coding Style]:                                                CODING_STYLE.md
  [commit template]:                                             .gitmessage

# See Also

- [Rules for managing Pull Requests](PULL_REQUEST_MANAGEMENT.md)
- [Code of conduct](CODE_OF_CONDUCT.md)
