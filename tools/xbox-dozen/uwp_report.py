"""Sum up a UWP compile check as one GitHub annotation, readable through the API."""
import re, sys, collections
log = open(sys.argv[1], encoding='utf-8', errors='replace').read()
found = collections.defaultdict(set)
for path, msg in re.findall(r'^(.*?)\(\d+,\d+\): (?:fatal )?error:? (.*)$', log, re.M):
    path = path.replace('\\', '/')
    path = path[path.find('runtime/'):] if 'runtime/' in path else path
    found[path].add(msg.strip()[:110])
missing = set(re.findall(r'undefined symbol: (.*)$', log, re.M)) | set(re.findall(r'unresolved external symbol (.*?) referenced', log))
other = set(re.findall(r'^(?:lld-link: error|LINK : fatal error|CMake Error)(.*)$', log, re.M))
out = [f'{len(found)} files with errors, {sum(map(len, found.values()))} distinct; {len(missing)} missing at link']
out += sorted(m.strip()[:120] for m in missing) + sorted(o.strip()[:200] for o in other if 'undefined symbol' not in o)
for path in sorted(found):
    names = sorted({(re.search(r"'([^']+)'", m) or [None, m])[1] for m in found[path]})
    out.append(f'{path}: {", ".join(names)}')
if not found and not missing:
    out += log.splitlines()[-30:]
text = '\n'.join(out)[:60000]
print(text)
print('::notice title=UWP check::' + text.replace('%', '%25').replace('\r', '').replace('\n', '%0A'))
