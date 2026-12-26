#!/usr/bin/env python3
"""Export MiniSearch's SQLite index for the client-side static demo."""

import argparse
import json
import sqlite3
import sys
from pathlib import Path


def export_index(database_path: Path, output_path: Path) -> int:
    database_uri = f"{database_path.resolve().as_uri()}?mode=ro"
    with sqlite3.connect(database_uri, uri=True) as connection:
        connection.row_factory = sqlite3.Row
        documents = [
            {
                "url": row["url"],
                "title": row["title"],
                "description": row["description"],
                "content": row["content"],
                "length": row["document_length"],
                "terms": {},
            }
            for row in connection.execute(
                """
                SELECT d.url, d.title, d.description, d.content, i.document_length
                FROM indexed_documents AS i
                JOIN documents AS d ON d.url = i.url
                ORDER BY d.url
                """
            )
        ]
        by_url = {document["url"]: document for document in documents}
        for row in connection.execute(
            "SELECT url, term, term_frequency FROM postings ORDER BY url, term"
        ):
            by_url[row["url"]]["terms"][row["term"]] = row["term_frequency"]

    output_path.parent.mkdir(parents=True, exist_ok=True)
    with output_path.open("w", encoding="utf-8") as output:
        json.dump(
            {"version": 1, "documents": documents},
            output,
            ensure_ascii=False,
            separators=(",", ":"),
        )
        output.write("\n")
    return len(documents)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", required=True, type=Path, help="MiniSearch SQLite database")
    parser.add_argument(
        "--output",
        required=True,
        type=Path,
        help="Destination JSON file (for example frontend/index.json)",
    )
    args = parser.parse_args()
    try:
        count = export_index(args.db, args.output)
    except (OSError, sqlite3.Error, KeyError) as error:
        parser.error(str(error))
    print(f"Exported {count} indexed documents to {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
