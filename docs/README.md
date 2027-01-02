# LiberNT documentation

These pages explain the general logic of LiberNT: the rules that several files share. A comment in the code explains the line next to it, and a page here explains the design the line belongs to.

The website publishes them in the [LiberNT wiki](https://libernt.com/wiki/).

## Pages

- [Applications](applications/README.md)
- [Drivers](drivers/README.md)
- [Graphics](graphics/README.md)
- [Kernel](kernel/README.md)
- [Service start order](services/README.md)

## How to write a page

- One topic per page. Start with a title and one short paragraph that says what the page is about.
- State the rule first, then the reason. Use a table when the reader looks something up.
- Name the function, field or option, so that a search in the source finds it. Do not give line numbers.
- Write only what the source, a specification or a test run shows. Mark a known gap as a gap.
- When a change alters a rule described here, update the page in the same change.
- Add the page to the list of its directory's `README.md`. The wiki takes the title, the summary and the order from there.
