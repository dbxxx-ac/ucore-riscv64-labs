#!/usr/bin/env python3
"""Standalone COW state model. Page identifiers are indexes into Python tuples."""

from collections import Counter
from dataclasses import dataclass, replace


@dataclass(frozen=True)
class Mapping:
    page: int
    may_write: bool
    writable: bool
    cow: bool


@dataclass(frozen=True)
class State:
    values: tuple
    mappings: tuple

    def read(self, owner):
        return self.values[self.mappings[owner].page]

    def refs(self):
        return Counter(mapping.page for mapping in self.mappings)


def initial_state():
    return State((17, 53), (
        Mapping(0, True, False, True),
        Mapping(0, True, False, True),
        Mapping(1, False, False, False),
    ))


def checked_write(state, owner, value):
    mapping = state.mappings[owner]
    if not mapping.may_write or not (mapping.writable or mapping.cow):
        return state, False
    values = list(state.values)
    mappings = list(state.mappings)
    page = mapping.page
    if mapping.cow:
        if state.refs()[page] > 1:
            page = len(values)
            values.append(values[mapping.page])
        mappings[owner] = replace(mapping, page=page, writable=True, cow=False)
    values[page] = value
    return State(tuple(values), tuple(mappings)), True


def observer_unchanged(before, after, observer):
    return before.read(observer) == after.read(observer)


def main():
    writer, observer, readonly = range(3)
    before = initial_state()
    assert before.refs() == {0: 2, 1: 1}
    assert before.read(writer) == before.read(observer) == 17

    # A fixture for the invalid outcome, with no actual memory write interface.
    invalid = State((41, 53), before.mappings)
    assert invalid.refs() == before.refs()
    assert invalid.read(writer) == invalid.read(observer) == 41
    assert not observer_unchanged(before, invalid, observer)
    print("Invalid observation: shared ID 0, refs 2, observer 17 -> 41; invariant rejects it.")

    fresh = initial_state()
    after, success = checked_write(fresh, writer, 41)
    assert success and after.read(writer) == 41
    assert observer_unchanged(fresh, after, observer)
    assert after.mappings[writer].page != after.mappings[observer].page
    assert after.mappings[writer].writable and not after.mappings[writer].cow
    assert after.refs() == {0: 1, 1: 1, 2: 1}
    print("Checked write: writer ID 0 -> 2, refs 1 each, observer remains 17.")

    unchanged, success = checked_write(after, readonly, 99)
    assert not success and unchanged == after and unchanged.read(readonly) == 53
    print("Read-only write rejected; value and mappings unchanged.")

    released = Counter(mapping.page for mapping in after.mappings)
    for mapping in after.mappings:
        released[mapping.page] -= 1
    assert all(count == 0 for count in released.values())
    print("Model mappings released: all reference counts returned to zero.")


if __name__ == "__main__":
    main()
