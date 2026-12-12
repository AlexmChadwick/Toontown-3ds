"""Check both sides of the fake server's login rejection without a socket."""
import asyncio
from pathlib import Path
import secrets
import struct
import sys
from types import SimpleNamespace
from unittest.mock import AsyncMock, Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fake_server as fixture


async def check():
    login = fixture.CLS['AstronLoginManager'].getFieldByName('requestLogin')
    marker = secrets.token_hex(16).encode()
    for payload in (struct.pack('<H', len(marker) + 8) + marker,
                    struct.pack('<H', len(marker) + 1) + marker + b'\xff'):
        writer = Mock(drain=AsyncMock())
        writer.get_extra_info.return_value = 'local'
        client = fixture.ClientConn(None, writer, SimpleNamespace(clerks=''))
        logs = []
        with patch.object(fixture, 'log', logs.append):
            await client.handle_field(fixture.LOGIN_MANAGER, login.getNumber(), payload)
        assert client.closed and client.token is None
        assert len(logs) == 1 and writer.write.call_count == 1
        output = logs[0].encode() + writer.write.call_args.args[0]
        assert marker not in output and marker.hex().encode() not in output


if __name__ == '__main__':
    asyncio.run(check())
    print('PASS local login errors omit credentials')
