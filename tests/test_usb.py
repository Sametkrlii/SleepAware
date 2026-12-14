import unittest
from unittest.mock import Mock
from sleepaware_usb import export_csv, owner_command


class USBTests(unittest.TestCase):
    def test_disconnected_wifi_and_split_row(self):
        device = Mock()
        data = '86400,19,,2,-5\n86405,18,,3,-5\n86460,,45,0,-5\n'
        device.request.side_effect = [
            (404, {}), (200, dict(wifiBagli=False, kayitBellek=True, epoch=9*86400)),
            (200, dict(csv=data[:8], next=8, more=True)),
            (200, dict(csv=data[8:], next=len(data), more=False)),
        ] + [(200, dict(csv='', next=0, more=False))]*8
        self.assertEqual(export_csv(device).splitlines()[1:], [b'86405,18,,3', b'86460,,45,0'])
        self.assertEqual(device.request.call_args_list[3].args, ('HISTORY 1 8',))

    def test_no_clock(self):
        device = Mock()
        device.request.side_effect = [(200,[1]), (200,dict(csv='86400,1,2,3\n',next=12,more=False))]
        self.assertTrue(export_csv(device).endswith(b'86400,1,2,3\n'))

    def test_interruption(self):
        for bad in [(503,{}), (200,dict(csv='',next=0,more=True)), (200,dict(csv='x',next=4,more=False))]:
            device = Mock()
            device.request.side_effect = [(200,[1]), bad]
            with self.assertRaises(ValueError):
                export_csv(device)

    def test_allowlist(self):
        proof = 'a'*64
        self.assertEqual(owner_command(dict(action=['READ'],proof=[proof])), 'OWNER '+proof+' READ')
        for action in ['RELEASE', 'MOVE '+'b'*64]:
            self.assertEqual(owner_command(dict(action=[action],proof=[proof])), 'OWNER '+proof+' '+action)
        for value in ['MOVE bad','MOVE '+'a'*64+'\nSTATUS','SAVED','PANEL DAY','READ\nSTATUS','HISTORY']:
            with self.assertRaises(ValueError):
                owner_command(dict(action=[value],proof=[proof]))
        with self.assertRaises(ValueError):
            owner_command(dict(action=['READ'],proof=['bad']))


if __name__ == '__main__':
    unittest.main()
