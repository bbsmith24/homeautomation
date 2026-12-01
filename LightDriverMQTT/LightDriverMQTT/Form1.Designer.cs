namespace LightDriverMQTT
{
    partial class Form1
    {
        /// <summary>
        ///  Required designer variable.
        /// </summary>
        private System.ComponentModel.IContainer components = null;

        /// <summary>
        ///  Clean up any resources being used.
        /// </summary>
        /// <param name="disposing">true if managed resources should be disposed; otherwise, false.</param>
        protected override void Dispose(bool disposing)
        {
            if (disposing && (components != null))
            {
                components.Dispose();
            }
            base.Dispose(disposing);
        }

        #region Windows Form Designer generated code

        /// <summary>
        ///  Required method for Designer support - do not modify
        ///  the contents of this method with the code editor.
        /// </summary>
        private void InitializeComponent()
        {
            components = new System.ComponentModel.Container();
            btn_PublishPattern = new Button();
            btn_ConnectMQTT = new Button();
            btn_StartTimer = new Button();
            delayTimer = new System.Windows.Forms.Timer(components);
            nUD_SetDelay = new NumericUpDown();
            label1 = new Label();
            txt_PatternToPublish = new TextBox();
            button1 = new Button();
            button2 = new Button();
            button3 = new Button();
            ((System.ComponentModel.ISupportInitialize)nUD_SetDelay).BeginInit();
            SuspendLayout();
            // 
            // btn_PublishPattern
            // 
            btn_PublishPattern.Location = new Point(8, 35);
            btn_PublishPattern.Margin = new Padding(2);
            btn_PublishPattern.Name = "btn_PublishPattern";
            btn_PublishPattern.Size = new Size(98, 23);
            btn_PublishPattern.TabIndex = 0;
            btn_PublishPattern.Text = "Publish";
            btn_PublishPattern.UseVisualStyleBackColor = true;
            btn_PublishPattern.Click += sendPattern_Click;
            // 
            // btn_ConnectMQTT
            // 
            btn_ConnectMQTT.Location = new Point(8, 7);
            btn_ConnectMQTT.Margin = new Padding(2);
            btn_ConnectMQTT.Name = "btn_ConnectMQTT";
            btn_ConnectMQTT.Size = new Size(98, 24);
            btn_ConnectMQTT.TabIndex = 1;
            btn_ConnectMQTT.Text = "Disconnected";
            btn_ConnectMQTT.UseVisualStyleBackColor = true;
            btn_ConnectMQTT.Click += connectMQTT_Click;
            // 
            // btn_StartTimer
            // 
            btn_StartTimer.BackColor = Color.Red;
            btn_StartTimer.Location = new Point(121, 7);
            btn_StartTimer.Margin = new Padding(2);
            btn_StartTimer.Name = "btn_StartTimer";
            btn_StartTimer.Size = new Size(98, 24);
            btn_StartTimer.TabIndex = 2;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.UseVisualStyleBackColor = false;
            btn_StartTimer.Click += startTimer_Click;
            // 
            // delayTimer
            // 
            delayTimer.Interval = 500;
            delayTimer.Tick += DelayTimer_Tick;
            // 
            // nUD_SetDelay
            // 
            nUD_SetDelay.Increment = new decimal(new int[] { 10, 0, 0, 0 });
            nUD_SetDelay.Location = new Point(274, 8);
            nUD_SetDelay.Margin = new Padding(2);
            nUD_SetDelay.Maximum = new decimal(new int[] { 5000, 0, 0, 0 });
            nUD_SetDelay.Minimum = new decimal(new int[] { 10, 0, 0, 0 });
            nUD_SetDelay.Name = "nUD_SetDelay";
            nUD_SetDelay.Size = new Size(78, 23);
            nUD_SetDelay.TabIndex = 3;
            nUD_SetDelay.Value = new decimal(new int[] { 250, 0, 0, 0 });
            nUD_SetDelay.ValueChanged += setDelay_ValueChanged;
            // 
            // label1
            // 
            label1.AutoSize = true;
            label1.Location = new Point(231, 10);
            label1.Margin = new Padding(2, 0, 2, 0);
            label1.Name = "label1";
            label1.Size = new Size(36, 15);
            label1.TabIndex = 4;
            label1.Text = "Delay";
            // 
            // txt_PatternToPublish
            // 
            txt_PatternToPublish.Font = new Font("Consolas", 10F);
            txt_PatternToPublish.Location = new Point(111, 35);
            txt_PatternToPublish.Margin = new Padding(2);
            txt_PatternToPublish.Name = "txt_PatternToPublish";
            txt_PatternToPublish.Size = new Size(418, 23);
            txt_PatternToPublish.TabIndex = 5;
            txt_PatternToPublish.Text = "0000000000000000 0000000000000000 0000000000000000";
            // 
            // button1
            // 
            button1.Location = new Point(111, 62);
            button1.Margin = new Padding(2);
            button1.Name = "button1";
            button1.Size = new Size(78, 26);
            button1.TabIndex = 6;
            button1.Text = "increment 1";
            button1.UseVisualStyleBackColor = true;
            button1.Click += button1_Click;
            // 
            // button2
            // 
            button2.Location = new Point(231, 64);
            button2.Margin = new Padding(2);
            button2.Name = "button2";
            button2.Size = new Size(78, 26);
            button2.TabIndex = 7;
            button2.Text = "increment 2";
            button2.UseVisualStyleBackColor = true;
            // 
            // button3
            // 
            button3.Location = new Point(351, 64);
            button3.Margin = new Padding(2);
            button3.Name = "button3";
            button3.Size = new Size(78, 26);
            button3.TabIndex = 8;
            button3.Text = "increment 3";
            button3.UseVisualStyleBackColor = true;
            // 
            // Form1
            // 
            AcceptButton = btn_PublishPattern;
            AutoScaleDimensions = new SizeF(7F, 15F);
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(560, 270);
            Controls.Add(button3);
            Controls.Add(button2);
            Controls.Add(button1);
            Controls.Add(txt_PatternToPublish);
            Controls.Add(label1);
            Controls.Add(nUD_SetDelay);
            Controls.Add(btn_StartTimer);
            Controls.Add(btn_ConnectMQTT);
            Controls.Add(btn_PublishPattern);
            Margin = new Padding(2);
            Name = "Form1";
            Text = "Christmas Light Driver";
            ((System.ComponentModel.ISupportInitialize)nUD_SetDelay).EndInit();
            ResumeLayout(false);
            PerformLayout();
        }

        #endregion

        private Button btn_PublishPattern;
        private Button btn_ConnectMQTT;
        private Button btn_StartTimer;
        private System.Windows.Forms.Timer delayTimer;
        private NumericUpDown nUD_SetDelay;
        private Label label1;
        private TextBox txt_PatternToPublish;
        private Button button1;
        private Button button2;
        private Button button3;
    }
}
