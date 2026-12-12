"""Check fake server login errors and opt-in district fixtures without sockets."""
from argparse import Namespace
import asyncio
from pathlib import Path
import secrets
import struct
import sys
from unittest.mock import AsyncMock, Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fake_server as fixture


async def check_login():
    login = fixture.CLS['AstronLoginManager'].getFieldByName('requestLogin')
    marker = secrets.token_hex(16).encode()
    for payload in (struct.pack('<H', len(marker) + 8) + marker,
                    struct.pack('<H', len(marker) + 1) + marker + b'\xff'):
        writer = Mock(drain=AsyncMock())
        writer.get_extra_info.return_value = 'local'
        client = fixture.ClientConn(None, writer, Namespace(clerks=''))
        logs = []
        with patch.object(fixture, 'log', logs.append):
            await client.handle_field(fixture.LOGIN_MANAGER, login.getNumber(), payload)
        assert client.closed and client.token is None
        assert len(logs) == 1 and writer.write.call_count == 1
        output = logs[0].encode() + writer.write.call_args.args[0]
        assert marker not in output and marker.hex().encode() not in output


async def check_district():
    ids = [value for name, value in vars(fixture).items() if name.endswith('_ID')]
    assert len(ids) == len(set(ids))
    # Loopy, battle and web fixtures instantiate ClientConn without estate options.
    for options, expected in (
        (Namespace(clerks=''), [fixture.TIME_MANAGER_ID]),
        (Namespace(clerks='', estate=True), [fixture.TIME_MANAGER_ID, fixture.ESTATE_MANAGER_ID]),
    ):
        client = fixture.ClientConn(None, Mock(), options)
        packets = []
        with patch.object(client, 'send', packets.append), patch.object(fixture, 'log'):
            await client.add_interest(1, 1, fixture.DISTRICT_ID, fixture.UBER_ZONE)
        entered = [struct.unpack_from('<I', packet, 2)[0] for packet in packets
                   if struct.unpack_from('<H', packet)[0] == fixture.CLIENT_ENTER_OBJECT_REQUIRED]
        assert entered == expected


if __name__ == '__main__':
    asyncio.run(check_login())
    asyncio.run(check_district())
    print('PASS local login redaction and district fixture compatibility')
