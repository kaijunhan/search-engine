"""Remove duplicate words from a text file (case-insensitive)."""

from pathlib import Path

INPUT_FILE = "stopwords.txt"
OUTPUT_FILE = "stopwords_filtered.txt"


def remove_duplicates() -> None:
    path = Path(INPUT_FILE)
    if not path.exists():
        print(f"Error: '{INPUT_FILE}' not found.")
        return

    words = path.read_text().lower().split()
    seen = set()
    unique = []
    for word in words:
        if word not in seen:
            seen.add(word)
            unique.append(word)

    Path(OUTPUT_FILE).write_text("\n".join(unique) + "\n")
    print(
        f"Done — {len(words)} words → {len(unique)} unique. Saved to '{OUTPUT_FILE}'."
    )


if __name__ == "__main__":
    remove_duplicates()