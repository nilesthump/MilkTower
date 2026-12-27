"""对自主 C++ 的语法树做结构审查，阈值对应 docs/development/cpp.md。"""

from collections import defaultdict
import re

from dependencies import source_files

FILE_LIMITS = {
    ".hpp": (250, 500), ".h": (250, 500), ".cpp": (500, 1000), ".c": (500, 1000),
    ".inl": (300, 600), "test": (500, 1000), "cmake": (200, 400),
}
FUNCTION_LIMITS = {"lines": (50, 100), "nesting": (3, 5), "complexity": (10, 20),
                   "parameters": (5, 8)}
CLASS_LIMITS = {"publicMethods": (15, None), "fields": (15, None),
                "injectionCandidates": (5, None), "inheritance": (2, None)}
CONTROLS = {"if_statement", "for_statement", "for_range_loop", "while_statement",
            "do_statement", "switch_statement", "catch_clause", "conditional_expression"}


def parser():
    try:
        from tree_sitter import Language, Parser
        import tree_sitter_cpp
    except ImportError as error:
        raise ValueError("复杂度分析需先运行 python -m pip install -r tools/requirements.txt") from error
    return Parser(Language(tree_sitter_cpp.language()))


def text(node):
    return node.text.decode("utf-8") if node else ""


def walk(node):
    yield node
    for child in node.named_children:
        yield from walk(child)


def declarator(node):
    item = node.child_by_field_name("declarator")
    while item and item.type != "function_declarator":
        item = item.child_by_field_name("declarator")
    if not item:
        return "", []
    parameters = item.child_by_field_name("parameters")
    args = [text(p) for p in parameters.named_children if "parameter" in p.type] if parameters else []
    return text(item.child_by_field_name("declarator")), args


def function_metrics(node):
    body = node.child_by_field_name("body")
    name, args = declarator(node)
    if not body or not name:
        return None
    if name in ("TEST", "TEST_F", "TEST_P") and len(args) == 2:
        name, args = ".".join(args), []
    lines, complexity, nesting = set(), 1, 0

    def visit(part, depth):
        nonlocal complexity, nesting
        if part.type == "comment":
            return
        if part.type in CONTROLS:
            if part.parent.type != "else_clause":
                depth += 1
            nesting = max(nesting, depth)
            if part.type != "switch_statement":
                complexity += 1
        elif part.type == "case_statement" and part.child_by_field_name("value"):
            complexity += 1
        elif part.type == "binary_expression" and text(part.child_by_field_name("operator")) in ("&&", "||"):
            complexity += 1
        if part.child_count == 0 and part.type not in ("{", "}", ";"):
            lines.add(part.start_point.row)
        for child in part.children:
            visit(child, depth)

    visit(body, 0)
    return {"name": name, "parameters": len(args), "complexity": complexity,
            "nesting": nesting, "lines": len(lines)}


def class_metrics(node):
    name = text(node.child_by_field_name("name"))
    body = node.child_by_field_name("body")
    if not body or not name:
        return None
    public = node.type == "struct_specifier"
    pure = True
    bases, fields, methods, injected, business = [], 0, 0, 0, False
    for base in node.named_children:
        if base.type == "base_class_clause":
            bases = [text(item).split("::")[-1] for item in base.named_children
                     if item.type in ("type_identifier", "qualified_identifier")]
    for child in body.named_children:
        if child.type == "access_specifier":
            public = text(child) == "public"
            continue
        method, args = declarator(child)
        if method == name:
            # 构造参数只是依赖候选。忽略标量、字符串、自身的拷贝/移动构造参数。
            count = sum(not re.search(r"\b(?:bool|int|float|double|char|size_t|string|string_view|"
                                      r"u?int\d+_t|" + re.escape(name) + r")\b", arg)
                        for arg in args)
            injected = max(injected, count)
        elif method and not method.startswith(("~", "operator")):
            pure = pure and text(child.child_by_field_name("default_value")) == "0"
            methods += int(public)
            business = True
        elif child.type == "field_declaration" and not method:
            if not any(text(c) == "static" for c in child.named_children):
                fields += len(child.children_by_field_name("declarator"))
    return {"name": name, "publicMethods": methods, "fields": fields, "bases": bases,
            "injectionCandidates": injected, "dataOnly": not business,
            "pureInterface": pure and business and fields == 0}


def flags(record, limits):
    review = {}
    for key, (suggested, required) in limits.items():
        if required is not None and record[key] > required:
            review[key] = "required"
        elif record[key] >= suggested:
            review[key] = "suggested"
    return review


def analyze(root):
    syntax = parser()
    files, functions, classes, parse_notes = [], [], [], []
    base_map = defaultdict(set)
    for file in source_files(root):
        path = file.relative_to(root).as_posix()
        data = file.read_bytes()
        category = "test" if path.startswith("tests/") else file.suffix
        if file.name == "CMakeLists.txt":
            category = "cmake"
        item = {"path": path, "lines": len(data.splitlines())}
        item["review"] = flags(item, {"lines": FILE_LIMITS[category]})
        files.append(item)
        if category == "cmake":
            continue
        tree = syntax.parse(data)
        for node in walk(tree.root_node):
            if node.is_error or node.is_missing:
                parse_notes.append(f"{path}:{node.start_point.row + 1}")
            if node.type == "function_definition":
                record = function_metrics(node)
                if record:
                    record["review"] = flags(record, FUNCTION_LIMITS)
                    functions.append({"path": path, "line": node.start_point.row + 1, **record})
            elif node.type in ("class_specifier", "struct_specifier"):
                record = class_metrics(node)
                if record:
                    base_map[record["name"]].update(record["bases"])
                    classes.append({"path": path, "line": node.start_point.row + 1, **record})

    def depth(name, visited):
        if name in visited:
            return 0
        return max((1 + depth(base, visited | {name}) for base in base_map[name] if base in base_map),
                   default=0)

    for record in classes:
        record["inheritance"] = depth(record["name"], set())
        record["review"] = {} if record["dataOnly"] else flags(record, CLASS_LIMITS)

    return {"files": files, "functions": functions, "classes": classes, "parseNotes": parse_notes}
