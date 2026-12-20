"""Prevent accidental introduction of the system web applet into runtime code."""
from pathlib import Path
import re
root = Path(__file__).resolve().parents[1]
for path in (root / 'app' / 'source').rglob('*'):
    if path.suffix not in ('.cpp','.hpp','.c','.h'):
        continue
    if re.search(r'\b(?:webNewsCreate|webPageCreate|webConfigShow|webConfigSet\w+|webReplyGet\w+|WebCommonConfig|WebCommonReply|AppletId_(?:Web|OfflineWeb|LoginShare|WifiWebAuth))\b', path.read_text()):
        raise SystemExit(f'System browser API is prohibited: {path}')
print('PASS native-only application sources')
