import json
import os

here = os.path.dirname(os.path.abspath(__file__))
version_file = os.path.join(here, os.pardir, 'version.json')

with open(version_file, 'r', encoding='utf-8') as f:
    info = json.load(f)

version = str(info['version'])
version_quad = str(info.get('versionQuad', version + '.0'))

with open(os.path.join(here, 'version.h'), 'w', encoding='utf-8', newline='\n') as f:
    f.write('#pragma once\n')
    f.write('#define APP_VERSION_STR L"%s"\n' % version)
    f.write('#define APP_VERSION_QUAD L"%s"\n' % version_quad)
    f.write('#define APP_VERSION_COMMA %s\n' %
            ','.join(str(int(p)) for p in version_quad.split('.')))
    f.write('#define APP_VERSION_RC "%s"\n' % version_quad)
    f.write('#define APP_DISPLAY_NAME L"%s"\n' %
            str(info.get('displayName', 'Student-Nightmare-Neo')).replace('\\', '\\\\').replace('"', '\\"'))
    f.write('#define APP_PUBLISHER L"%s"\n' %
            str(info.get('publisher', 'Francis442024')).replace('\\', '\\\\').replace('"', '\\"'))

manifest = '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity version="%s" processorArchitecture="amd64" name="StudentNightmareNeo.Installer" type="win32"/>
  <description>Student-Nightmare-Neo Installer</description>
  <dependency>
    <dependentAssembly>
      <assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" publicKeyToken="6595b64144ccf1df" language="*"/>
    </dependentAssembly>
  </dependency>
</assembly>
''' % version_quad
with open(os.path.join(here, 'installer.manifest'), 'w', encoding='utf-8', newline='\r\n') as f:
    f.write(manifest)

print(version)
