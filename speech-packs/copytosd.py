import argparse
import shutil
import sys
from pathlib import Path


def print_progress_bar(current: int, total: int, bar_length: int = 35):
    percent = (current / total) * 100 if total > 0 else 100.0
    filled = int(bar_length * current // total) if total > 0 else bar_length
    bar = "#" * filled + "-" * (bar_length - filled)
    sys.stdout.write(f"\rCopying: [{bar}] {percent:5.1f}% ({current}/{total})")
    sys.stdout.flush()
    if current == total:
        sys.stdout.write("\n")


def mirror_structure_and_files(source_path: str = "DF", dest_path: str = "DS"):
    source = Path(source_path)
    dest = Path(dest_path)

    if not source.exists():
        raise FileNotFoundError(f"Source folder '{source_path}' does not exist.")

    dest.mkdir(parents=True, exist_ok=True)

    # ------------------------------------------------------------------
    # PHASE 1: Scan and create subfolders in sorted order
    # ------------------------------------------------------------------
    subfolders = sorted([item for item in source.iterdir() if item.is_dir()])

    for folder in subfolders:
        target_folder = dest / folder.name
        target_folder.mkdir(parents=True, exist_ok=True)

    print(f"Phase 1 complete: Created {len(subfolders)} subfolder(s) in '{dest_path}'.")

    # ------------------------------------------------------------------
    # PHASE 2: Copy file contents in sorted order
    # ------------------------------------------------------------------
    copy_queue = []

    # Queue root files in sorted order
    for file in sorted([item for item in source.iterdir() if item.is_file()]):
        copy_queue.append((file, dest / file.name))

    # Queue files inside subfolders in sorted order
    for folder in subfolders:
        target_folder = dest / folder.name
        for file in sorted([item for item in folder.iterdir() if item.is_file()]):
            copy_queue.append((file, target_folder / file.name))

    total_files = len(copy_queue)

    if total_files > 0:
        print_progress_bar(0, total_files)
        for index, (src_file, dst_file) in enumerate(copy_queue, start=1):
            shutil.copy2(src_file, dst_file)
            print_progress_bar(index, total_files)

    print(f"Phase 2 complete: Copied {total_files} file(s) across all folders.")


def existing_dir(path_str):
    path = Path(path_str)
    if not path.is_dir():
        raise argparse.ArgumentTypeError(
            f"'{path}' is not a valid directory"
        )
    return path


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Copy Speech-Pack files to microSD card with predictable file copy order."
    )
    parser.add_argument(
        "--src",
        "-s",
        default="sdcard",
        type=existing_dir,
        help="Path to the local directory containing Speech-Pack files (default: 'sdcard')",
    )
    parser.add_argument(
        "--dest",
        "-d",
        type=existing_dir,
        required=True,
        help="Path to destination microSD card (e.g. 'D:/')",
    )

    args = parser.parse_args()
    mirror_structure_and_files(args.src, args.dest)