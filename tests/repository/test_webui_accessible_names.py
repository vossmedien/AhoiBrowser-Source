import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
RESOURCES = ROOT / "overlay/chromium/src/chrome/browser/resources"


def opening_tags(source: str, names: tuple[str, ...]):
    """Yields (line, attributes) of each opening tag.

    A `>` inside a quoted attribute value or a ${...} expression (including
    nested braces) does not end the tag.
    """
    for match in re.finditer(r"<(%s)\b" % "|".join(names), source):
        depth = 0
        quote = ""
        index = match.end()
        while index < len(source):
            if source.startswith("${", index):
                depth += 1
                index += 2
                continue
            char = source[index]
            if depth:
                if char == "{":
                    depth += 1
                elif char == "}":
                    depth -= 1
            elif quote:
                if char == quote:
                    quote = ""
            elif char in "\"'":
                quote = char
            elif char == ">":
                break
            index += 1
        yield (
            source.count("\n", 0, match.start()) + 1,
            source[match.end():index],
        )


# Attribute names start after whitespace, so data-role= or aria-label-x= do
# not count. role="none" and role="presentation" prohibit a name as well.
NAME = re.compile(r"(?<![\w-])aria-label(ledby)?\s*=")
NAMEABLE_ROLE = re.compile(
    r"(?<![\w-])role\s*=\s*[\"']?(?!(none|presentation)\b)[\w$]"
)


def unnamed_role_offenders(source: str) -> list[int]:
    return [
        line
        for line, attributes in opening_tags(source, ("div", "span"))
        if NAME.search(attributes) and not NAMEABLE_ROLE.search(attributes)
    ]


class WebUiAccessibleNameTests(unittest.TestCase):
    def test_named_generic_elements_carry_a_role(self) -> None:
        # Chromium's WebUI DCHECKs on a prohibited accessible name: aria-label
        # on a div or span without a role (#53). Lists and groups need theirs.
        templates = sorted(RESOURCES.rglob("*.html.ts"))
        self.assertTrue(templates)
        offenders = [
            f"{template.relative_to(RESOURCES)}:{line}"
            for template in templates
            for line in unnamed_role_offenders(
                template.read_text(encoding="utf-8")
            )
        ]
        self.assertEqual([], offenders)

    def test_scanner_finds_a_named_div_inside_template_expressions(self) -> None:
        source = (
            "${items.map(item => html`\n"
            '<div class="row" aria-label="${item.name}">x</div>`)}\n'
            '<div role="list" aria-label="ok"></div>\n'
            '<section aria-label="region"></section>\n'
        )
        self.assertEqual([2], unnamed_role_offenders(source))

    def test_scanner_sees_past_nested_braces_quotes_and_lookalike_roles(
        self,
    ) -> None:
        source = (
            '<div class="${f({a: 1})}" @click=${() => {go();}} aria-label="a">\n'
            '<span title="1 > 0" aria-label="b"></span>\n'
            '<div data-role="list" aria-label="c"></div>\n'
            '<div role="presentation" aria-label="d"></div>\n'
            '<div role="${this.role_}" aria-label="ok"></div>\n'
        )
        self.assertEqual([1, 2, 3, 4], unnamed_role_offenders(source))


if __name__ == "__main__":
    unittest.main()
