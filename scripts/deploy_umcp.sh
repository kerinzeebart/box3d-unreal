#!/usr/bin/env bash
# Deploys the Box3D plugin into the UMCP project as "BOX3D-UMCP" and builds it.
#
#   UMCP_PROJECT=/path/to/Project scripts/deploy_umcp.sh   # override target
#
# The deploy copies the working tree's Box3DLibrary lib/ and include/ (build
# artifacts excluded from git) — run scripts/build_ue_lib.sh first if missing.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$REPO_ROOT/unreal/HostProject/Plugins/Box3D"
UMCP_DIR="${UMCP_PROJECT:-/Users/bb/Documents/Unreal Projects/UMCP}"
DST="$UMCP_DIR/Plugins/BOX3D-UMCP"
UPROJECT="$(ls "$UMCP_DIR"/*.uproject | head -1)"
ENGINE="/Users/Shared/Epic Games/UE_5.8"

if [[ ! -f "$SRC/Source/Box3DLibrary/lib/Mac/libbox3d.a" ]]; then
	echo "Box3DLibrary lib missing; running build_ue_lib.sh first..."
	"$REPO_ROOT/scripts/build_ue_lib.sh"
fi

mkdir -p "$DST"
rsync -a --delete \
	--exclude 'Binaries/' --exclude 'Intermediate/' --exclude 'Box3D.uplugin' \
	"$SRC/" "$DST/"

# Rename the plugin descriptor; UE requires <PluginDir>/<PluginDir>.uplugin.
python3 - "$SRC/Box3D.uplugin" "$DST/BOX3D-UMCP.uplugin" <<'EOF'
import json, sys
src, dst = sys.argv[1], sys.argv[2]
with open(src) as f:
    plugin = json.load(f)
plugin["FriendlyName"] = "BOX3D-UMCP"
plugin["Description"] = "Box3D physics engine (deployed from box3d-unreal). " + plugin.get("Description", "")
with open(dst, "w") as f:
    json.dump(plugin, f, indent="\t")
    f.write("\n")
EOF

# Register the plugin in the .uproject (idempotent).
python3 - "$UPROJECT" <<'EOF'
import json, sys
path = sys.argv[1]
with open(path) as f:
    project = json.load(f)
plugins = project.setdefault("Plugins", [])
if not any(p.get("Name") == "BOX3D-UMCP" for p in plugins):
    plugins.append({"Name": "BOX3D-UMCP", "Enabled": True})
    with open(path, "w") as f:
        json.dump(project, f, indent="\t")
        f.write("\n")
    print("Registered BOX3D-UMCP in", path)
else:
    print("BOX3D-UMCP already registered in", path)
EOF

echo "Building UMCPEditor..."
"$ENGINE/Engine/Build/BatchFiles/Mac/Build.sh" UMCPEditor Mac Development -Project="$UPROJECT" -waitmutex

echo "OK: deployed to $DST"
