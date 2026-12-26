import json
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
EXPORTER = ROOT / "tools" / "export_static_index.py"


class StaticIndexExportTests(unittest.TestCase):
    def test_exports_only_indexed_documents_and_their_stored_terms(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            temporary_path = Path(temporary_directory)
            database_path = temporary_path / "minisearch.sqlite"
            output_path = temporary_path / "export" / "index.json"
            with sqlite3.connect(database_path) as database:
                database.executescript(
                    """
                    CREATE TABLE documents (
                        url TEXT PRIMARY KEY,
                        title TEXT NOT NULL,
                        description TEXT NOT NULL,
                        content TEXT NOT NULL
                    );
                    CREATE TABLE indexed_documents (
                        url TEXT PRIMARY KEY,
                        document_length INTEGER NOT NULL
                    );
                    CREATE TABLE postings (
                        url TEXT NOT NULL,
                        term TEXT NOT NULL,
                        term_frequency INTEGER NOT NULL
                    );
                    INSERT INTO documents VALUES
                        ('https://example.org/indexed', 'A page', 'Summary', 'stored body'),
                        ('https://example.org/excluded', 'Restricted page', '', 'licensed content'),
                        ('https://example.org/unindexed', 'Not indexed', '', 'ignored body');
                    INSERT INTO indexed_documents VALUES
                        ('https://example.org/indexed', 2),
                        ('https://example.org/excluded', 2);
                    INSERT INTO postings VALUES
                        ('https://example.org/indexed', 'body', 1),
                        ('https://example.org/indexed', 'stored', 1),
                        ('https://example.org/excluded', 'content', 1),
                        ('https://example.org/excluded', 'licensed', 1);
                    """
                )

            subprocess.run(
                [
                    sys.executable,
                    str(EXPORTER),
                    "--db",
                    str(database_path),
                    "--output",
                    str(output_path),
                    "--exclude-url",
                    "https://example.org/excluded",
                ],
                check=True,
                capture_output=True,
                text=True,
            )

            exported = json.loads(output_path.read_text(encoding="utf-8"))
            self.assertEqual(exported["version"], 1)
            self.assertEqual(len(exported["documents"]), 1)
            self.assertEqual(exported["documents"][0]["url"], "https://example.org/indexed")
            self.assertEqual(exported["documents"][0]["content"], "stored body")
            self.assertEqual(exported["documents"][0]["length"], 2)
            self.assertEqual(exported["documents"][0]["terms"], {"body": 1, "stored": 1})


if __name__ == "__main__":
    unittest.main()
