"""Promote scalar guest state in straight-line regions with no runtime calls."""
import re

OPS = frozenset(("MOV", "MOVSX", "MOVZX", "LEA", "PUSH", "POP",
                 "ADD", "SUB", "AND", "OR", "XOR", "CMP", "TEST",
                 "INC", "DEC", "NOT", "NEG"))
FIELDS = re.compile(r"c->(?:r\[[0-7]\]|eflags_(?:cf|zf|sf|of|pf|af))\b|c->r\[[0-7]\]")
WRITES = re.compile(r"(c->(?:r\[[0-7]\]|eflags_\w+))\s*(?:[+-]?=)(?!=)")
CALLS = re.compile(r"\b([A-Za-z_]\w*)\(")
ALLOWED_CALLS = {"rd8", "rd16", "rd32", "wr8", "wr16", "wr32", "parity8"}
STACK_ADDR = r"(?:c->r\[4\]|\(c->r\[4\] \+ 0x[0-9a-f]+u\))"
STACK_STORE = re.compile(r"wr32\((" + STACK_ADDR + r"), (.+)\);")
STACK_LOAD = re.compile(r"rd32\((" + STACK_ADDR + r")\)")


def safe(body):
    text = "\n".join(body)
    return (not re.search(r"\bc\b", FIELDS.sub("", text))
            and set(CALLS.findall(text)) <= ALLOWED_CALLS
            and not re.search(r"\b(goto|return|if|else)\b", text))


def promote(instructions):
    """Return the fast region and its number of forwarded dword loads.

    Maintain the actual guest stack stores. Reuse a stored dword only while
    ESP is unchanged and no intervening write can alias the slot.
    """
    text = "\n".join(line for body in instructions for line in body)
    fields = sorted(set(FIELDS.findall(text)))
    written = set(WRITES.findall(text))
    names = {field: "local_" + field[3:].replace("[", "").replace("]", "")
             for field in fields}
    prefix = [f"uint32_t {names[field]} = {field};" for field in fields]
    suffix = [f"{field} = {names[field]};" for field in fields if field in written]
    slots = {}
    stack_vars = []
    fast = []
    forwarded = 0
    for instructions_lines in instructions:
        fast.append("{")
        for line in instructions_lines:
            # PUSH/POP contain an explicit ESP change and sometimes a store
            # on the same line. Forget old slots before and after these lines.
            changes_sp = "c->r[4]" in WRITES.findall(line)
            if changes_sp:
                slots.clear()

            def load(match):
                nonlocal forwarded
                local = slots.get(match[1])
                if local:
                    forwarded += 1
                return local or match[0]

            line = STACK_LOAD.sub(load, line)
            store = STACK_STORE.fullmatch(line)
            if store:
                addr, value = store.groups()
                # A differently aligned dword may overlap an older store.
                slots.clear()
                name = f"stack_value_{len(stack_vars)}"
                stack_vars.append(f"uint32_t {name};")
                slots[addr] = name
                fast.append("    " + FIELDS.sub(lambda match: names[match[0]],
                                                f"{name} = {value};"))
                line = f"wr32({addr}, {name});"
            elif re.search(r"\bwr(?:8|16|32)\(", line):
                slots.clear()
            line = FIELDS.sub(lambda match: names[match[0]], line)
            line = re.sub(r"\bwr(8|16|32)\(", r"recomp_raw_wr\1(", line)
            fast.append("    " + line)
        fast.append("}")
    return prefix + stack_vars + fast + suffix, forwarded
