class Finding(tuple):
    def __new__(cls, level, subject, message, targets):
        item = super().__new__(cls, (level, subject, message))
        item.targets = tuple(targets)
        return item


def owned(findings, targets):
    return [Finding(level, subject, message, targets) for level, subject, message in findings]


class Results(list):
    def __init__(self):
        super().__init__()
        self.target = None

    def append(self, finding):
        level, subject, message = finding
        targets = [self.target] if self.target is not None else ()
        super().append(Finding(level, subject, message, targets))
