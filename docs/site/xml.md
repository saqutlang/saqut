---
title: "xml"
description: "Read, build and write XML documents."
---

**XML** is a text format made of **elements**. An element has a name, written as a tag like `<note>`, may have **attributes** like `to="Ada"`, and holds text and other elements. The `xml` module reads and writes it.

```saqut title="first.sqt"
import { parseXml, XmlNode } from "xml";

Result<void> work() {
    let note : XmlNode = parseXml("<note to=\"Ada\"><body>See you</body></note>")?;
    print(note.name);
    print(note.attribute("to") ?? "nobody");
    print(note.child("body")?.text());
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
note
Ada
See you
```

`parseXml` gives the outermost element. `attribute` gives `null` when there is no such attribute, so `??` supplies another value. `child` finds the one inner element with a name.

## Reading

- `Result<XmlNode> parseXml(text : string)`<br />the outermost element; the error says the line, the column and what was expected

Members of `XmlNode`:

- `XmlNode[] children()`<br />the inner elements, in order
- `XmlNode[] children(name : string)`<br />those with this name; only direct children, not deeper ones
- `Result<XmlNode> child(name : string)`<br />exactly one child of this name; none and several are errors
- `opt<string> attribute(name : string)`<br />the value of an attribute, or `null`
- `string text()`<br />all the text in the element and below, white space included

The types, whose fields you can read directly:

- `struct XmlNode { name : string; attributes : XmlAttribute[]; content : XmlPart[]; }`
- `struct XmlAttribute { name : string; value : string; }`
- `struct XmlPart { text : string; element : opt<XmlNode>; }`<br />one piece of the content: a child element, or a run of text (then `element` is `null`)

Comments are not kept.

```saqut title="walk.sqt"
import { parseXml, XmlNode, XmlPart, XmlAttribute } from "xml";

Result<void> work() {
    let list : XmlNode = parseXml("<list a=\"1\" b=\"2\">one <item>two</item> three <!-- hidden --><item>four</item><other/></list>")?;
    print(list.children().length);
    print(list.children("item").length);
    print(list.text());
    for (const pair : XmlAttribute in list.attributes) {
        print(pair.name + "=" + pair.value);
    }
    for (const part : XmlPart in list.content) {
        let element : XmlNode = part.element else {
            print("text: " + part.text);
            continue;
        };
        print("element: " + element.name);
    }
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
3
2
one two three four
a=1
b=2
text: one 
element: item
text:  three 
element: item
element: other
```

## Building and writing

- `XmlNode newXmlNode(name : string)`<br />an element with nothing in it
- `void setAttribute(name : string, value : string)`<br />adds an attribute or changes its value
- `void addText(text : string)`<br />text at the end of the content
- `void addChild(child : XmlNode)`<br />an element at the end; the element itself, not a copy
- `Result<string> toString()`<br />the element as XML, without added white space

`toString` replaces characters such as `<` and `&` with their XML forms, so you write text as it is.

```saqut title="build.sqt"
import { newXmlNode, XmlNode } from "xml";

Result<void> work() {
    let book : XmlNode = newXmlNode("book");
    book.setAttribute("id", "1");
    book.setAttribute("id", "2");
    let title : XmlNode = newXmlNode("title");
    title.addText("Cats & <dogs>");
    book.addChild(title);
    print(book.toString()?);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
<book id="2"><title>Cats &amp; &lt;dogs&gt;</title></book>
```

## When something is wrong

A **DOCTYPE** (a part that defines a document's rules and abbreviations) is refused. This keeps a document from reading other files or growing without limit. Namespaces (`a:b`) are ordinary names. Elements nest at most 512 deep, and the input is UTF-8.

```saqut title="errors.sqt"
import { parseXml, newXmlNode, XmlNode } from "xml";

void show(text : string) {
    let root : XmlNode = parseXml(text) catch e {
        print(e.message);
        return;
    };
    let item : XmlNode = root.child("item") catch e {
        print(e.message);
        return;
    };
    print(item.text());
}

int main() {
    show("<a><item>ok</item></a>");
    show("<a><item></a>");
    show("<a/>");
    show("<a><item/><item/></a>");
    show("<!DOCTYPE a><a/>");
    let wrong : XmlNode = newXmlNode("two words");
    let text : string = wrong.toString() catch e {
        print(e.message);
        return 0;
    };
    print(text);
    return 0;
}
```

```text output
ok
line 1, column 10: expected </item>, found </a> (<item> starts at line 1, column 4)
expected one child <item> of <a>, found none
expected one child <item> of <a>, found 2
line 1, column 1: expected the root element, found a DOCTYPE (DTDs and entity definitions are not supported)
toString: expected an XML name, found "two words"
```

## Exercise

Add up the `price` attributes of the `item` elements.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { parseXml, XmlNode } from "xml";

Result<int> total(text : string) {
    let sum : int = 0;
    for (const item : XmlNode in parseXml(text)?.children("item")) {
        sum += int.parse(item.attribute("price") ?? "0")?;
    }
    return sum;
}

int main() {
    print(total("<cart><item price=\"3\"/><item price=\"4\"/></cart>") ?? -1);
    return 0;
}
```

```text output
7
```

</details>
