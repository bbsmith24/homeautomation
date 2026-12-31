using HiveMQtt.Client;
using HiveMQtt.Client.Events;
using HiveMQtt.Client.Results;
using HiveMQtt.MQTT5.ReasonCodes;

namespace LightDriverMQTT
{

    public partial class Form1 : Form
    {
        const string CommandTopic = "MQTTXMAS/Command";

        UInt16[] messageVal = { 0x0000, 0x0000, 0xFFFF };

        int counter = 0;
        HiveMQClient? client;
        bool isConnected;

        // reconnect after an unexpected disconnect - waits between attempts, last value repeats
        static readonly int[] reconnectDelaysMs = { 1000, 2000, 5000, 10000, 30000 };
        bool reconnecting;       // reconnect loop is running
        bool connecting;         // a connect attempt is in progress
        bool closing;            // form is closing - stop reconnecting
        int pattern1Index = 0;
        int pattern1Length = 64;
        ushort[] pattern1 = { 0b0000000000000001,
                              0b0000000000000010,
                              0b0000000000000100,
                              0b0000000000001000,
                              0b0000000000010000,
                              0b0000000000100000,
                              0b0000000001000000,
                              0b0000000010000000,
                              0b0000000100000000,
                              0b0000001000000000,
                              0b0000010000000000,
                              0b0000100000000000,
                              0b0001000000000000,
                              0b0010000000000000,
                              0b0100000000000000,
                              0b1000000000000000,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000000000001,
                              0b0000000000000011,
                              0b0000000000000111,
                              0b0000000000001111,
                              0b0000000000011111,
                              0b0000000000111111,
                              0b0000000001111111,
                              0b0000000011111111,
                              0b0000000111111111,
                              0b0000001111111111,
                              0b0000011111111111,
                              0b0000111111111111,
                              0b0001111111111111,
                              0b0011111111111111,
                              0b0111111111111111,
                              0b1111111111111111,
                              0b1111111111111110,
                              0b1111111111111100,
                              0b1111111111111000,
                              0b1111111111110000,
                              0b1111111111100000,
                              0b1111111111000000,
                              0b1111111110000000,
                              0b1111111100000000,
                              0b1111111000000000,
                              0b1111110000000000,
                              0b1111100000000000,
                              0b1111000000000000,
                              0b1110000000000000,
                              0b1100000000000000,
                              0b1000000000000000,
                              0b0000000000000000
        };
        // the pattern sent by hand (buttons and Publish), one value per controller
        ushort[] curPattern = { 0, 0, 0 };
        // the output each increment button last lit (1-16, 0 = none)
        int[] incrementOutput = { 0, 0, 0 };
        // the 01-16 buttons, in output order - they show the first controller's field
        Button[] ledButtons;

        public Form1()
        {
            InitializeComponent();
            ledButtons = new Button[] { btn_LED_0_01, btn_LED_0_02, btn_LED_0_03, btn_LED_0_04,
                                        btn_LED_0_05, btn_LED_0_06, btn_LED_0_07, btn_LED_0_08,
                                        btn_LED_0_09, btn_LED_0_10, btn_LED_0_11, btn_LED_0_12,
                                        btn_LED_0_13, btn_LED_0_14, btn_LED_0_15, btn_LED_0_16 };
            // start at the delay the box shows (ValueChanged only fires when it changes)
            delayTimer.Interval = (int)nUD_SetDelay.Value;
            UpdateConnectButton();
        }

        // connect button shows the connection state: green "Connected" or red "Disconnected"
        private void UpdateConnectButton()
        {
            btn_ConnectMQTT.UseVisualStyleBackColor = false;
            btn_ConnectMQTT.BackColor = isConnected ? Color.Green : Color.Red;
            btn_ConnectMQTT.Text = isConnected ? "Connected" : "Disconnected";
        }

        // one connect attempt - true if connected. Runs on the UI thread (no ConfigureAwait(false))
        // so the button can be updated directly
        public async Task<bool> ConnectToBrokerAsync()
        {
            if (connecting)
            {
                return false;
            }
            connecting = true;
            try
            {
                DisposeClient();
                Random random = new Random(DateTime.Now.Millisecond);
                string clientId = "LightDriverMQTT_" + random.Next().ToString();
                // broker and login are in Secrets.cs (not committed - copy Secrets.example.cs)
                string password = Secrets.MqttPassword;
                string username = Secrets.MqttUser;
                string broker = Secrets.MqttBroker;
                var options = new HiveMQClientOptionsBuilder()
                                    .WithBroker(broker)
                                    .WithPort(Secrets.MqttPort)
                                    .WithUserName(username)
                                    .WithPassword(password)
                                    .WithClientId(clientId)
                                    .Build();
                HiveMQClient newClient = new HiveMQClient(options);
                newClient.AfterDisconnect += Client_AfterDisconnect;
                ConnectResult connectResult;
                try
                {
                    connectResult = await newClient.ConnectAsync();
                }
                catch (Exception ex)
                {
                    // broker unreachable, network down, ...
                    System.Diagnostics.Debug.WriteLine("Connect failed! " + ex.Message);
                    newClient.AfterDisconnect -= Client_AfterDisconnect;
                    newClient.Dispose();
                    isConnected = false;
                    return false;
                }
                if (connectResult.ReasonCode == ConnAckReasonCode.Success)
                {
                    client = newClient;
                    isConnected = true;
                    System.Diagnostics.Debug.WriteLine("Connected successfully!");
                    return true;
                }
                System.Diagnostics.Debug.WriteLine("Connect failed! " + connectResult.ToString());
                newClient.AfterDisconnect -= Client_AfterDisconnect;
                newClient.Dispose();
                isConnected = false;
                return false;
            }
            finally
            {
                connecting = false;
                if (!reconnecting)
                {
                    UpdateConnectButton();
                }
            }
        }

        // fired by HiveMQtt on its own thread - hand over to the UI thread
        private void Client_AfterDisconnect(object? sender, AfterDisconnectEventArgs e)
        {
            if (closing || IsDisposed)
            {
                return;
            }
            try
            {
                BeginInvoke(() =>
                {
                    // ignore events from a client that's already been replaced
                    if (!ReferenceEquals(sender, client))
                    {
                        return;
                    }
                    System.Diagnostics.Debug.WriteLine("Disconnected, clean: " + e.CleanDisconnect);
                    ConnectionLost();
                });
            }
            catch (InvalidOperationException)
            {
                // form handle gone (closing)
            }
        }

        // connection dropped (disconnect event or a failed publish) - go red and keep retrying
        private void ConnectionLost()
        {
            isConnected = false;
            UpdateConnectButton();
            _ = ReconnectLoopAsync();
        }

        private async Task ReconnectLoopAsync()
        {
            if (reconnecting || closing)
            {
                return;
            }
            reconnecting = true;
            try
            {
                for (int attempt = 0; !closing; attempt++)
                {
                    int delayMs = reconnectDelaysMs[Math.Min(attempt, reconnectDelaysMs.Length - 1)];
                    await Task.Delay(delayMs);
                    if (closing)
                    {
                        break;
                    }
                    if (await ConnectToBrokerAsync())
                    {
                        break;
                    }
                }
            }
            finally
            {
                reconnecting = false;
                if (!closing)
                {
                    UpdateConnectButton();
                }
            }
        }

        private void DisposeClient()
        {
            if (client == null)
            {
                return;
            }
            client.AfterDisconnect -= Client_AfterDisconnect;
            try
            {
                client.Dispose();
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Client dispose: " + ex.Message);
            }
            client = null;
        }

        // true if connected, otherwise says so and returns false
        private bool CheckConnected(string action)
        {
            if (isConnected && client != null)
            {
                return true;
            }
            MessageBox.Show("Connect to the MQTT broker before " + action + ".", "Not Connected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return false;
        }

        private void StopTimer()
        {
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
        }

        // bit for an output (1-16): output 1 is the first character of a field
        private static ushort OutputMask(int output)
        {
            return (ushort)(1 << (16 - output));
        }

        // light the 01-16 buttons for the outputs that are on in the first controller's field
        private void ShowFirstField()
        {
            for (int output = 1; output <= 16; output++)
            {
                ledButtons[output - 1].BackColor = (curPattern[0] & OutputMask(output)) != 0 ? Color.Red : Color.Gray;
            }
        }

        // send curPattern - stops the timer, which would overwrite it on its next tick.
        // Callers check the connection first
        private async void SendCurrentPattern()
        {
            string payloadStr = "";
            for (int idx = 0; idx < 3; idx++)
            {
                payloadStr += curPattern[idx].ToString("B16") + " ";
            }
            txt_PatternToPublish.Text = payloadStr;
            ShowFirstField();
            StopTimer();
            try
            {
                await client!.PublishAsync(CommandTopic, payloadStr);
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
            }
        }

        // Publish: send the pattern box - 3 x 16 '0'/'1' separated by spaces
        private void sendPattern_Click(object sender, EventArgs e)
        {
            if (!CheckConnected("publishing"))
            {
                return;
            }
            // same format the timer sends: three 16 character binary fields, any whitespace between
            string[] fields = txt_PatternToPublish.Text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (fields.Length != 3 || fields.Any(f => f.Length != 16 || f.Any(c => c != '0' && c != '1')))
            {
                MessageBox.Show("Enter three 16 digit binary values (0 and 1 only) separated by spaces, e.g.\n\n1010101010101010 0000111100001111 1111000011110000",
                                "Invalid Pattern", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                txt_PatternToPublish.Focus();
                return;
            }
            // the buttons carry on from the published pattern
            for (int idx = 0; idx < 3; idx++)
            {
                curPattern[idx] = Convert.ToUInt16(fields[idx], 2);
            }
            SendCurrentPattern();
        }

        private async void connectMQTT_Click(object sender, EventArgs e)
        {
            // already connected, or the reconnect loop is already on it
            if (isConnected || reconnecting || connecting)
            {
                return;
            }
            if (!await ConnectToBrokerAsync())
            {
                // first connect failed - nothing to resume, so stop the timer
                StopTimer();
            }
        }

        private async void DelayTimer_Tick(object sender, EventArgs e)
        {
            String payloadStr;
            if (!isConnected || client == null)
            {
                if (reconnecting)
                {
                    return;   // keep the timer running, the pattern resumes once reconnected
                }
                counter = 0;
                StopTimer();
                return;
            }
            if (counter < 0)
            {
                messageVal[1] = 0x0000;
                messageVal[2] = 0x0000;
            }
            else
            {
                messageVal[1] = (UInt16)((0x0000 | (1 << counter)));
                messageVal[2] = (UInt16)((0x0000 | (1 << (15 - counter))));
            }
            if (pattern1Index >= pattern1Length)
                pattern1Index = 0;
            messageVal[0] = pattern1[pattern1Index++];
            payloadStr = "";
            for (int idx = 0; idx < 3; idx++)
            {
                payloadStr += messageVal[idx].ToString("B16") + " ";
            }

            try
            {
                await client.PublishAsync(CommandTopic, payloadStr);
            }
            catch (Exception ex)
            {
                // connection dropped between ticks - retry the same frame after reconnecting
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
                return;
            }

            counter = counter + 1 < 16 ? counter + 1 : -1;
        }
        private void startTimer_Click(object sender, EventArgs e)
        {
            if (delayTimer.Enabled)
            {
                StopTimer();
            }
            else
            {
                if (!CheckConnected("starting the timer"))
                {
                    return;
                }

                delayTimer.Enabled = true;
                btn_StartTimer.Text = "Stop Timer";
                btn_StartTimer.BackColor = Color.Green;
            }
        }

        // disconnect cleanly on exit so the broker doesn't wait for a keep-alive timeout
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            closing = true;
            delayTimer.Enabled = false;
            HiveMQClient? c = client;
            if (c != null)
            {
                c.AfterDisconnect -= Client_AfterDisconnect;
                if (isConnected)
                {
                    try
                    {
                        // off the UI thread so it can't deadlock waiting for this thread
                        Task.Run(() => c.DisconnectAsync()).Wait(2000);
                    }
                    catch (Exception ex)
                    {
                        System.Diagnostics.Debug.WriteLine("Disconnect on close: " + ex.Message);
                    }
                }
                DisposeClient();
            }
            base.OnFormClosing(e);
        }

        private void setDelay_ValueChanged(object sender, EventArgs e)
        {
            delayTimer.Interval = (int)nUD_SetDelay.Value;
        }

        // increment button for a controller (0-2): each click lights the next output, 1 to 16, then all off
        private void Increment(int field)
        {
            if (!CheckConnected("publishing"))
            {
                return;
            }
            incrementOutput[field] = incrementOutput[field] >= 16 ? 0 : incrementOutput[field] + 1;
            curPattern[field] = incrementOutput[field] == 0 ? (ushort)0 : OutputMask(incrementOutput[field]);
            SendCurrentPattern();
        }

        private void button1_Click(object sender, EventArgs e)
        {
            Increment(0);
        }

        private void button2_Click(object sender, EventArgs e)
        {
            Increment(1);
        }

        private void button3_Click(object sender, EventArgs e)
        {
            Increment(2);
        }

        // 01-16: light just that output on the first controller, or turn it off if it's the only one lit
        private void LedButton(int output)
        {
            if (!CheckConnected("publishing"))
            {
                return;
            }
            ushort mask = OutputMask(output);
            curPattern[0] = curPattern[0] == mask ? (ushort)0 : mask;
            // increment 1 carries on from here
            incrementOutput[0] = curPattern[0] == 0 ? 0 : output;
            SendCurrentPattern();
        }

        private void Form1_Load(object sender, EventArgs e)
        {

        }

        private void btn_LED_0_01_Click(object sender, EventArgs e) { LedButton(1); }
        private void btn_LED_0_02_Click(object sender, EventArgs e) { LedButton(2); }
        private void btn_LED_0_03_Click(object sender, EventArgs e) { LedButton(3); }
        private void btn_LED_0_04_Click(object sender, EventArgs e) { LedButton(4); }
        private void btn_LED_0_05_Click(object sender, EventArgs e) { LedButton(5); }
        private void btn_LED_0_06_Click(object sender, EventArgs e) { LedButton(6); }
        private void btn_LED_0_07_Click(object sender, EventArgs e) { LedButton(7); }
        private void btn_LED_0_08_Click(object sender, EventArgs e) { LedButton(8); }
        private void btn_LED_0_09_Click(object sender, EventArgs e) { LedButton(9); }
        private void btn_LED_0_10_Click(object sender, EventArgs e) { LedButton(10); }
        private void btn_LED_0_11_Click(object sender, EventArgs e) { LedButton(11); }
        private void btn_LED_0_12_Click(object sender, EventArgs e) { LedButton(12); }
        private void btn_LED_0_13_Click(object sender, EventArgs e) { LedButton(13); }
        private void btn_LED_0_14_Click(object sender, EventArgs e) { LedButton(14); }
        private void btn_LED_0_15_Click(object sender, EventArgs e) { LedButton(15); }
        private void btn_LED_0_16_Click(object sender, EventArgs e) { LedButton(16); }
    }
}
