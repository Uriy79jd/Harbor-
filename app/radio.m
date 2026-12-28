/* Bluetooth for OpenHarmony: what iOS lets an app do with low-energy devices. iOS tells no addresses, so each device gets one made from the
 * identifier that iOS uses for it. iOS asks the person the first time the system looks for devices. */
#import <CoreBluetooth/CoreBluetooth.h>
#include <CommonCrypto/CommonDigest.h>
#include "../kernel/harbor.h"

@interface Radio : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
@end
/* A device that is connected, or about to be. */
@interface Device : NSObject { @public CBPeripheral *p; int left; bool up; NSMutableArray *offers; NSMutableIndexSet *reads; uint8_t address[6]; } @end
@implementation Device @end

static void (*tell)(NSString *);
static dispatch_queue_t work;               /* everything here happens on it */
static CBCentralManager *central;
static Radio *me;
static bool wanted;                         /* the system looks for devices */
static NSMutableDictionary<NSUUID *, CBPeripheral *> *seen;
static NSMutableDictionary<NSUUID *, Device *> *devices;
static NSMutableDictionary<NSData *, NSUUID *> *addresses;

static void address_of(NSUUID *id, uint8_t a[6]) {
    uint8_t u[16], d[CC_SHA256_DIGEST_LENGTH];
    [id getUUIDBytes:u];
    CC_SHA256(u, 16, d);
    memcpy(a, d, 6), a[5] |= 0xC0;          /* a random one that stays */
    addresses[[NSData dataWithBytes:a length:6]] = id;
}
static void bytes_of(CBUUID *id, uint8_t to[16]) {          /* the last byte first */
    static const uint8_t base[16] = { 0, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5F, 0x9B, 0x34, 0xFB };
    uint8_t b[16]; NSData *d = id.data; const uint8_t *p = d.bytes;
    memcpy(b, base, 16);
    if (d.length == 16) memcpy(b, p, 16); else if (d.length == 2) memcpy(b + 2, p, 2); else if (d.length == 4) memcpy(b, p, 4);
    for (int i = 0; i < 16; i++) to[i] = b[15 - i];
}
static Device *device_at(const uint8_t *a) { NSUUID *id = addresses[[NSData dataWithBytes:a length:6]]; return id ? devices[id] : nil; }
static int entry_of(Device *d, id what) { NSUInteger i = d ? [d->offers indexOfObjectIdenticalTo:what] : NSNotFound; return i == NSNotFound ? -1 : (int)i; }
static int error_of(NSError *e) { return !e ? 0 : [e.domain isEqualToString:CBATTErrorDomain] ? (int)e.code : 0x0E; }

static void look(void) {
    if (central.state != CBManagerStatePoweredOn) return;
    if (wanted && !central.isScanning) [central scanForPeripheralsWithServices:nil options:@{ CBCentralManagerScanOptionAllowDuplicatesKey: @YES }];
    else if (!wanted && central.isScanning) [central stopScan];
}
static void gone(Device *d) { [devices removeObjectForKey:d->p.identifier]; harbor_radio_gone(d->address); }

/* Once everything is known: all of it in one list, in the order of the device. */
static void found(Device *d) {
    if (d->left || d->up) return;
    d->up = true;
    for (CBService *s in d->p.services) {
        [d->offers addObject:s];
        for (CBCharacteristic *c in s.characteristics) { [d->offers addObject:c]; for (CBDescriptor *e in c.descriptors) [d->offers addObject:e]; }
    }
    int n = (int)d->offers.count; harbor_gatt *g = calloc((size_t)n + 1, sizeof *g);
    for (int i = 0; i < n; i++) {
        CBAttribute *a = d->offers[(NSUInteger)i];
        bytes_of(a.UUID, g[i].uuid);
        g[i].kind = [a isKindOfClass:CBService.class] ? 1 : [a isKindOfClass:CBCharacteristic.class] ? 2 : 3;
        if (g[i].kind == 2) g[i].properties = (uint8_t)((CBCharacteristic *)a).properties;
    }
    tell([NSString stringWithFormat:@"harbor: a Bluetooth device is connected, with %d entries", n]);
    harbor_radio_connected(d->address, g, n);
    free(g);
}

@implementation Radio
- (void)centralManagerDidUpdateState:(CBCentralManager *)c {
    tell([NSString stringWithFormat:@"harbor: Bluetooth of iOS is in state %ld", (long)c.state]);       /* 5 on, 4 off, 3 not allowed */
    look();
    if (c.state != CBManagerStatePoweredOn) for (Device *d in devices.allValues) gone(d);
}
- (void)centralManager:(CBCentralManager *)c didDiscoverPeripheral:(CBPeripheral *)p advertisementData:(NSDictionary<NSString *, id> *)ad RSSI:(NSNumber *)rssi {
    uint8_t a[6], b[62]; size_t n = 0;               /* the chip shares it between two packets of 31 */
    address_of(p.identifier, a), seen[p.identifier] = p;
    b[n++] = 2, b[n++] = 1, b[n++] = 6;
    NSData *maker = ad[CBAdvertisementDataManufacturerDataKey];
    NSString *name = ad[CBAdvertisementDataLocalNameKey] ?: p.name;
    NSData *text = [name dataUsingEncoding:NSUTF8StringEncoding];
    if (text.length) { size_t k = MIN(text.length, 18); b[n++] = (uint8_t)(k + 1), b[n++] = k == text.length ? 9 : 8; memcpy(b + n, text.bytes, k), n += k; }
    for (CBUUID *u in ad[CBAdvertisementDataServiceUUIDsKey]) {
        size_t k = u.data.length;
        if (n + 2 + k > sizeof b || k == 4) continue;
        b[n++] = (uint8_t)(k + 1), b[n++] = k == 2 ? 2 : 6;
        for (size_t i = 0; i < k; i++) b[n++] = ((const uint8_t *)u.data.bytes)[k - 1 - i];
    }
    if (maker.length && maker.length <= 29 && n + 2 + maker.length <= sizeof b) { b[n++] = (uint8_t)(maker.length + 1), b[n++] = 0xFF; memcpy(b + n, maker.bytes, maker.length), n += maker.length; }
    NSDictionary<CBUUID *, NSData *> *more = ad[CBAdvertisementDataServiceDataKey];
    for (CBUUID *u in more) {
        NSData *v = more[u]; size_t k = u.data.length;
        if (k == 4 || v.length + k > 29 || n + 2 + k + v.length > sizeof b) continue;
        b[n++] = (uint8_t)(k + v.length + 1), b[n++] = k == 2 ? 0x16 : 0x21;
        for (size_t i = 0; i < k; i++) b[n++] = ((const uint8_t *)u.data.bytes)[k - 1 - i];
        memcpy(b + n, v.bytes, v.length), n += v.length;
    }
    int r = rssi.intValue;
    harbor_radio_seen(a, [ad[CBAdvertisementDataIsConnectable] boolValue], r >= 127 ? -90 : r, b, n);
}
- (void)centralManager:(CBCentralManager *)c didConnectPeripheral:(CBPeripheral *)p {
    Device *d = devices[p.identifier];
    if (!d) { [c cancelPeripheralConnection:p]; return; }
    p.delegate = self, d->left = 1;
    [p discoverServices:nil];
}
- (void)centralManager:(CBCentralManager *)c didFailToConnectPeripheral:(CBPeripheral *)p error:(NSError *)e { Device *d = devices[p.identifier]; if (d) gone(d); }
- (void)centralManager:(CBCentralManager *)c didDisconnectPeripheral:(CBPeripheral *)p error:(NSError *)e { Device *d = devices[p.identifier]; if (d && p.state == CBPeripheralStateDisconnected) gone(d); }      /* otherwise it is being called again already */
- (void)peripheral:(CBPeripheral *)p didDiscoverServices:(NSError *)e {
    Device *d = devices[p.identifier];
    if (!d) return;
    d->left += (int)p.services.count - 1;
    for (CBService *s in p.services) [p discoverCharacteristics:nil forService:s];
    found(d);
}
- (void)peripheral:(CBPeripheral *)p didDiscoverCharacteristicsForService:(CBService *)s error:(NSError *)e {
    Device *d = devices[p.identifier];
    if (!d) return;
    d->left += (int)s.characteristics.count - 1;
    for (CBCharacteristic *c in s.characteristics) [p discoverDescriptorsForCharacteristic:c];
    found(d);
}
- (void)peripheral:(CBPeripheral *)p didDiscoverDescriptorsForCharacteristic:(CBCharacteristic *)c error:(NSError *)e { Device *d = devices[p.identifier]; if (d) d->left--, found(d); }
- (void)peripheral:(CBPeripheral *)p didUpdateValueForCharacteristic:(CBCharacteristic *)c error:(NSError *)e {
    Device *d = devices[p.identifier]; int i = entry_of(d, c);
    if (i < 0) return;
    if ([d->reads containsIndex:(NSUInteger)i]) { [d->reads removeIndex:(NSUInteger)i]; harbor_radio_answer(d->address, i, error_of(e), c.value.bytes, c.value.length); }
    else if (!e) harbor_radio_news(d->address, i, c.value.bytes, c.value.length);
}
- (void)peripheral:(CBPeripheral *)p didUpdateValueForDescriptor:(CBDescriptor *)c error:(NSError *)e {
    Device *d = devices[p.identifier]; int i = entry_of(d, c); id v = c.value; uint16_t number;
    if (i < 0) return;
    NSData *b = [v isKindOfClass:NSData.class] ? v : [v isKindOfClass:NSString.class] ? [v dataUsingEncoding:NSUTF8StringEncoding] : nil;
    if ([v isKindOfClass:NSNumber.class]) number = [v unsignedShortValue], b = [NSData dataWithBytes:&number length:2];
    harbor_radio_answer(d->address, i, error_of(e), b.bytes, b.length);
}
- (void)peripheral:(CBPeripheral *)p didWriteValueForCharacteristic:(CBCharacteristic *)c error:(NSError *)e { Device *d = devices[p.identifier]; int i = entry_of(d, c); if (i >= 0) harbor_radio_answer(d->address, i, error_of(e), NULL, 0); }
- (void)peripheral:(CBPeripheral *)p didWriteValueForDescriptor:(CBDescriptor *)c error:(NSError *)e { Device *d = devices[p.identifier]; int i = entry_of(d, c); if (i >= 0) harbor_radio_answer(d->address, i, error_of(e), NULL, 0); }
- (void)peripheral:(CBPeripheral *)p didUpdateNotificationStateForCharacteristic:(CBCharacteristic *)c error:(NSError *)e { Device *d = devices[p.identifier]; int i = entry_of(d, c); if (i >= 0) harbor_radio_answer(d->address, i, error_of(e), NULL, 0); }
- (void)peripheral:(CBPeripheral *)p didModifyServices:(NSArray<CBService *> *)s { if (devices[p.identifier]) [central cancelPeripheralConnection:p]; }       /* the list is not right any more */
@end

/* ---- what the system wants; from threads of its programs, which do not wait ---- */
static void begin(void) { if (!central) central = [[CBCentralManager alloc] initWithDelegate:me queue:work options:@{ CBCentralManagerOptionShowPowerAlertKey: @NO }]; }
static void scan(bool on) { dispatch_async(work, ^{ wanted = on; if (on) begin(); look(); }); }
static void later(const uint8_t *a, void (^what)(NSData *)) { NSData *d = [NSData dataWithBytes:a length:6]; dispatch_async(work, ^{ what(d); }); }
static void join_(const uint8_t a[6]) {
    later(a, ^(NSData *w) {
        NSUUID *id = addresses[w]; CBPeripheral *p = id ? seen[id] : nil;
        if (!p || central.state != CBManagerStatePoweredOn) { harbor_radio_gone(w.bytes); return; }
        Device *d = [Device new];
        d->p = p, d->offers = [NSMutableArray new], d->reads = [NSMutableIndexSet new], memcpy(d->address, w.bytes, 6);
        devices[id] = d;
        [central connectPeripheral:p options:nil];
    });
}
static void leave(const uint8_t a[6]) {
    later(a, ^(NSData *w) { Device *d = device_at(w.bytes); if (d) { [devices removeObjectForKey:d->p.identifier]; [central cancelPeripheralConnection:d->p]; } });
}
static void with(const uint8_t a[6], int entry, void (^what)(Device *, id)) {
    later(a, ^(NSData *w) {
        Device *d = device_at(w.bytes);
        if (d && entry >= 0 && entry < (int)d->offers.count) what(d, d->offers[(NSUInteger)entry]);
        else harbor_radio_answer(w.bytes, entry, 0x0E, NULL, 0);
    });
}
static void read_(const uint8_t a[6], int entry) {
    with(a, entry, ^(Device *d, id o) {
        if ([o isKindOfClass:CBDescriptor.class]) [d->p readValueForDescriptor:o];
        else if (((CBCharacteristic *)o).properties & CBCharacteristicPropertyRead) { [d->reads addIndex:(NSUInteger)entry]; [d->p readValueForCharacteristic:o]; }
        else harbor_radio_answer(d->address, entry, 0x02, NULL, 0);
    });
}
static void write_(const uint8_t a[6], int entry, const uint8_t *b, size_t n, bool answer) {
    NSData *v = [NSData dataWithBytes:b length:n];
    with(a, entry, ^(Device *d, id o) {
        if ([o isKindOfClass:CBDescriptor.class]) { [d->p writeValue:v forDescriptor:o]; return; }
        CBCharacteristicProperties can = ((CBCharacteristic *)o).properties;
        if (answer ? can & CBCharacteristicPropertyWrite : can & CBCharacteristicPropertyWriteWithoutResponse) [d->p writeValue:v forCharacteristic:o type:answer ? CBCharacteristicWriteWithResponse : CBCharacteristicWriteWithoutResponse];
        else if (answer) harbor_radio_answer(d->address, entry, 0x03, NULL, 0);
    });
}
static void notify(const uint8_t a[6], int entry, bool on) {
    with(a, entry, ^(Device *d, id o) {
        if (((CBCharacteristic *)o).properties & (CBCharacteristicPropertyNotify | CBCharacteristicPropertyIndicate)) [d->p setNotifyValue:on forCharacteristic:o];
        else harbor_radio_answer(d->address, entry, 0x03, NULL, 0);
    });
}

/* Before booting. */
void radio_ready(void (*say)(NSString *)) {
    tell = say;
    if (![NSBundle.mainBundle objectForInfoDictionaryKey:@"NSBluetoothAlwaysUsageDescription"]) return;      /* iOS ends an app that uses it without saying why */
    work = dispatch_queue_create("harbor.bluetooth", DISPATCH_QUEUE_SERIAL), me = [Radio new];
    seen = [NSMutableDictionary new], devices = [NSMutableDictionary new], addresses = [NSMutableDictionary new];
    static const harbor_radio radio = { scan, join_, leave, read_, write_, notify };
    harbor_bluetooth(&radio);
}
