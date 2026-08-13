#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "dialog.h"
#include <QFileDialog>
#include <QMessageBox>

// ==========================================
// Konstruktor i Destruktor
// ==========================================

MainWindow::MainWindow(Services* services, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , services_main(services)
{
    ui->setupUi(this);

    // Inicjalizacja sieci
    tcpServer = new SerwerTCP(this);
    tcpClient = new KlientTCP(this);
    currentMode = Services::LOCAL;
    isSyncing = false;

    // Połączenie logiki GUI
    //connect(services_main, &Services::simulationUpdated, this, &MainWindow::updateGUIState);
    connect(services_main, &Services::simulationUpdated, this, [this]()
        {if (currentMode == Services::LOCAL)
                updateGUIState();
        });
    connect(services_main, &Services::configurationLoaded, this, &MainWindow::syncGUIParameters);

    // Połączenie sygnałów TCP (wspólne reakcje dla Klienta i Serwera)
    connect(tcpServer, &SerwerTCP::clientConnected, this, &MainWindow::onNetworkConnected);
    connect(tcpServer, &SerwerTCP::clientDisconnected, this, &MainWindow::onNetworkDisconnected);
    connect(tcpServer, &SerwerTCP::configReceived, this, &MainWindow::onConfigReceived);

    connect(tcpClient, &KlientTCP::connectedToServer, this, &MainWindow::onNetworkConnected);
    connect(tcpClient, &KlientTCP::disconnectedFromServer, this, &MainWindow::onNetworkDisconnected);
    connect(tcpClient, &KlientTCP::configReceived, this, &MainWindow::onConfigReceived);

    // Wykres Wartości Zadanej (W) i Wyjścia (Y)
    wykresWY = new Wykres(ui->plot_WY, "Regulacja (W vs Y)", "Wartość");
    wykresWY->add_series("Wartość Zadana (W)", Qt::red, false);  // Index 0
    wykresWY->add_series("Wyjście Obiektu (Y)", Qt::blue, false); // Index 1

    // Wykres Uchybu (E)
    wykresE = new Wykres(ui->plot_E, "Uchyb Regulacji (e)", "e");
    wykresE->add_series("Uchyb", Qt::darkGreen);

    // Wykres Sterowania (U) + sterowania po nasyceniu
    wykresU = new Wykres(ui->plot_U, "Sygnał Sterujący (u)", "u");
    wykresU->add_series("Sterowanie po nasyceniu", Qt::darkMagenta);
    wykresU->add_series("Sterowanie", Qt::magenta);
    wykresU->reverse_legend_order();


    // Wykres Składowych PID
    wykresPID = new Wykres(ui->plot_PID, "Składowe PID", "Wartość");
    wykresPID->add_series("P", Qt::red);
    wykresPID->add_series("I", Qt::green);
    wykresPID->add_series("D", Qt::blue);

    syncGUIParameters();
    updateGUIState();
    ui->polaczenie_show->setStyleSheet(
        "QRadioButton::indicator { width: 16px; height: 16px; }"
        "QRadioButton::indicator:unchecked { background-color: white; border: 1px solid gray; border-radius: 8px;}"
        "QRadioButton::indicator:checked { background-color: green; border: 1px solid green; border-radius: 8px;}"
        );
    ui->symulacja_wyrabianie->setStyleSheet(
        "QRadioButton::indicator { width: 16px; height: 16px; }"
        "QRadioButton::indicator:unchecked { background-color: red; border: 1px solid red; border-radius: 8px;}"
        "QRadioButton::indicator:checked { background-color: green; border: 1px solid green; border-radius: 8px;}"
        );
    //wysylanie ramek itp
    connect(tcpServer, &SerwerTCP::simFrameReceived, this, [this](SIMFrame ramka){
        ostatnioOdebranyPacketId=ramka.packet_id;

        services_main->updateCurrentValues(
            services_main->getCurrentW(),
            services_main->getCurrentU(),
            ramka.y,
            services_main->getCurrentW() - ramka.y);
           // updateGUIState();
    });

    connect(services_main, &Services::simulationUpdated, this, [this](){
        if (currentMode == Services::NETWORK_SERVER)
            wykonajKrokRegulatora();
    });
    connect(tcpClient, &KlientTCP::simFrameReceived,this,[this](SIMFrame ramka)
            {
        if (currentMode == Services::NETWORK_CLIENT)
            wykonajKrokObiektu(ramka); });

    connect(tcpClient, &KlientTCP::connectionError, this, &MainWindow::onConnectionError);
    ui->polaczenie_show->setVisible(false);
    ui->symulacja_wyrabianie->setVisible(false);


    // sprawdzanie czy ramki doszły
    connect(tcpServer, &SerwerTCP::simFrameReceived, this, [this](SIMFrame ramka){
        ostatnioOdebranyPacketId = ramka.packet_id;

        if (currentMode == Services::NETWORK_SERVER) {
            pakietyOdebrane++;
            ui->lbl_packets_received->setText(QString::number(pakietyOdebrane));
        }

        services_main->updateCurrentValues(
            services_main->getCurrentW(),
            services_main->getCurrentU(),
            ramka.y,
            services_main->getCurrentW() - ramka.y);
    });


}

MainWindow::~MainWindow()
{
    delete ui;
}

// ==========================================
// METODY SIECIOWE (Zabezpieczone)
// ==========================================
//kontrola symulacji


void MainWindow::wykonajKrokRegulatora()
{
    if(ostatnioOdebranyPacketId == currentPacketId)
    {
        kolejneSpóźnienia = 0;
        ui->symulacja_wyrabianie->setChecked(true);
    }
    else
    {
        kolejneSpóźnienia++;
        ui->symulacja_wyrabianie->setChecked(false);

        // Jeśli currentPacketId > 0, oznacza to, że wysłaliśmy pakiet, ale nie przyszedł na czas
        if (currentPacketId > 0) {
            pakietyStracone++;
            ui->lbl_packets_lost->setText(QString::number(pakietyStracone));
        }
    }


    double stareY = services_main->getCurrentY();
    double aktualneW = services_main->getGeneratorValue();
    double aktualneY= services_main->getCurrentY();
    double uchyb = aktualneW - aktualneY;
    double aktualneSterowanieU = services_main->computePID(uchyb);
    services_main->updateCurrentValues(aktualneW, aktualneSterowanieU, stareY, uchyb);
    SIMFrame ramkaDoWyslania;
    ramkaDoWyslania.time = services_main->getCurrentSimulationTime();
    ramkaDoWyslania.packet_id = ++currentPacketId;
    ramkaDoWyslania.u = aktualneSterowanieU;
    ramkaDoWyslania.w = aktualneW;
    if (tcpServer->getClientSocket()) {
        tcpServer->wyslijKonfiguracje(tcpServer->getClientSocket(), SimFrame, ramkaDoWyslania);
    }
    updateGUIState();
}


void MainWindow::wykonajKrokObiektu(SIMFrame odebranaRamka)
{
    // Sprawdzenie zgubionych pakietów (dziura w numeracji ID pakietów)
    if (ostatnioOdebranyPacketId != 0 && odebranaRamka.packet_id > ostatnioOdebranyPacketId + 1) {
        int straconeWTymKroku = (odebranaRamka.packet_id - ostatnioOdebranyPacketId - 1);
        pakietyStracone += straconeWTymKroku;
        ui->lbl_packets_lost->setText(QString::number(pakietyStracone));
    }

    // Zliczanie odebranego pakietu
    ostatnioOdebranyPacketId = odebranaRamka.packet_id;
    pakietyOdebrane++;
    ui->lbl_packets_received->setText(QString::number(pakietyOdebrane));

    double wyliczoneY = services_main->computeARX(odebranaRamka.u);
    double czas_do_aktu = odebranaRamka.time;
    double uchyb = odebranaRamka.w - wyliczoneY;

    services_main->updateCurrentValues(odebranaRamka.w, odebranaRamka.u, wyliczoneY, uchyb);
    SIMFrame ramkaOdpowiedzi;
    ramkaOdpowiedzi.packet_id = odebranaRamka.packet_id;
    ramkaOdpowiedzi.y = wyliczoneY;

    tcpClient->wyslijKonfiguracje(tcpClient->getServerSocket(), SimFrame, ramkaOdpowiedzi);
    services_main->setCurrentTime(odebranaRamka.time);
    updateGUIState();
}

void MainWindow::sendConfigIfConnected() {
    if (currentMode == Services::NETWORK_SERVER && tcpServer->isConnected()) {
        tcpServer->sendConfig(services_main->getConfigurationAsJson());
    } else if (currentMode == Services::NETWORK_CLIENT && tcpClient->isConnected()) {
        tcpClient->sendConfig(services_main->getConfigurationAsJson());
    }
}

void MainWindow::onConfigReceived(QJsonObject config) {
    // Kiedy otrzymamy config, nadpisujemy lokalne ustawienia i nie wysyłamy od razu z powrotem.
    // Metoda applyConfigurationFromJson wywoła sygnał configurationLoaded() -> syncGUIParameters()
    services_main->applyConfigurationFromJson(config);
}

void MainWindow::on_btn_ConnectServer_clicked() {
    services_main->set_current_mode(currentMode);
    if (currentMode != Services::LOCAL) return; // Zabezpieczenie: nic nie rób, jeśli już jesteśmy w trybie sieciowym

    QMessageBox::StandardButton reply = QMessageBox::question(this, "Potwierdź zmianę", "Przełączyć w tryb sieciowy jako REGULATOR (Serwer)?", QMessageBox::Yes|QMessageBox::No);
    if (reply == QMessageBox::Yes) {
        tcpServer->startServer(12345); // Domyślny port
        currentMode = Services::NETWORK_SERVER;

        setNetworkModeRegulator();
        // Opcjonalnie: ui->label_ConnectionStatus->setText("Oczekiwanie na klienta...");

    }
}

void MainWindow::on_btn_ConnectClient_clicked() {
    services_main->set_current_mode(currentMode);
    if (currentMode != Services::LOCAL) return;


    // Pobieramy adres IP wpisany przez użytkownika w GUI
    QString ip = ui->line_IPAddress->text().trimmed();
    if(ip.isEmpty()) {
        QMessageBox::warning(this, "Błąd połączenia", "Wpisz adres IP serwera przed próbą połączenia!");
        return;
    }
    QHostAddress address;
    if (!address.setAddress(ip)) {
        QMessageBox::critical(this, "Błąd", "Wprowadź poprawne IP!!");
        return;
    }
    if (QMessageBox::question(this, "Sieć", QString("Połączyć jako Obiekt (Klient) z adresem %1?").arg(ip)) == QMessageBox::Yes) {
        ui->btn_ConnectClient->setEnabled(false);
        ui->btn_ConnectServer->setEnabled(false);
        ui->btn_ConnectClient->setText("Łączenie...");
        currentMode = Services::NETWORK_CLIENT;
        tcpClient->connectToServer(ip, 12345);
       // currentMode = NETWORK_CLIENT;

        //setNetworkModeObject();
    }

}

void MainWindow::on_btn_Disconnect_clicked() {
    services_main->set_current_mode(currentMode);
    QMessageBox::StandardButton reply = QMessageBox::question(this, "Potwierdź zmianę", "Rozłączyć i wrócić do trybu stacjonarnego?", QMessageBox::Yes|QMessageBox::No);
    if (reply == QMessageBox::Yes) {
        if(currentMode == Services::NETWORK_SERVER) tcpServer->stopServer();
        if(currentMode == Services::NETWORK_CLIENT) tcpClient->disconnectFromServer();

        currentMode = Services::LOCAL;
        setLocalMode();
    }
}

void MainWindow::onNetworkConnected(QString ip) {
     services_main->set_current_mode(currentMode);
    ui->label_IP->setText(QString("Połączono z: %1").arg(ip));

    if (currentMode == Services::NETWORK_CLIENT) {
        ui->btn_ConnectClient->setText("Client");
        setNetworkModeObject();
    }
    // Przesyłamy początkowy config po ustanowieniu połączenia
    sendConfigIfConnected();
}
void MainWindow::onConnectionError(QString errorMsg) {
     services_main->set_current_mode(currentMode);
    // Wyrzucamy na ekran powiadomienie
    QMessageBox::critical(this, "Błąd połączenia", "Wprowadź poprawne IP!!\nSerwer nie odpowiada lub nie istnieje.\n\nSzczegóły: " + errorMsg);

    // Rozłączamy resztki połączenia i resetujemy GUI
    tcpClient->disconnectFromServer();
    ui->btn_ConnectClient->setText("Client");
    currentMode = Services::LOCAL;
    setLocalMode();
}
void MainWindow::onNetworkDisconnected() {
    // 1. Wyświetlamy komunikat. Wykonanie kodu zatrzymuje się tutaj, aż użytkownik kliknie "OK"
    QMessageBox::warning(this, "Rozłączono", "Utracono połączenie sieciowe. Aplikacja przechodzi w tryb stacjonarny.");

    // 2. KLUCZOWA ZMIANA: Najpierw ustalamy tryb na LOCAL
    currentMode = Services::LOCAL;

    // 3. Dopiero teraz przekazujemy ten tryb do backendu.
    // Dzięki temu backend odblokuje lokalne liczenie ARX i przywróci niebieski wykres.
    services_main->set_current_mode(currentMode);

    // 4. Odblokowanie interfejsu (przyciski suwaki itp.)
    setLocalMode();

    // 5. Automatyczne wznowienie symulacji (kontynuacja bez resetu wykresów)
    // Bezpiecznie zatrzymujemy poprzedni ewentualny timer:
    services_main->stopSimulation();

    // Pobieramy interwał i odpalamy lokalnie:
    int interval_ms = ui->SIM_DELAY->value();
    services_main->startSimulation(interval_ms);

    // Odpowiednio ustawiamy przyciski GUI, żeby wyglądało to na płynną kontynuację
    ui->SIM_start->setEnabled(false);
    ui->SIM_stop->setEnabled(true);
}

// --- Kontrola aktywacji widżetów ---
void MainWindow::setLocalMode() {
    // Odblokuj wszystkie panele i kontrolki
    ui->PID_wzmocnienie->setEnabled(true);
    ui->PID_T_i->setEnabled(true);
    ui->PID_T_d->setEnabled(true);
    ui->PID_calk_zew->setEnabled(true);
    ui->PID_calk_wew->setEnabled(true);
    ui->PID_reset_uchyb_pamieci->setEnabled(true);

    ui->amplitude->setEnabled(true);
    ui->gen_offset_spinBox->setEnabled(true);
    ui->gen_period_spinBox->setEnabled(true);
    // filling zalezy od radio - to się uaktualni z syncGUI
    ui->gen_activation_time->setEnabled(true);
    ui->sinusRadiobtn->setEnabled(true);
    ui->rectangleRadioBtn->setEnabled(true);

    ui->ARX_u_top_border->setEnabled(true);
    ui->ARX_u_bottom_border->setEnabled(true);
    ui->ARX_y_top_border->setEnabled(true);
    ui->ARX_y_bottom_border->setEnabled(true);
    ui->btn_ARX_ToggleU->setEnabled(true);
    ui->btn_ARX_ToggleY->setEnabled(true);
    ui->OPEN_ARX_SIDEPANEL->setEnabled(true);

    ui->SIM_start->setEnabled(true);
    ui->SIM_reset->setEnabled(true);
    ui->SIM_DELAY->setEnabled(true);

    ui->FILE_LOAD->setEnabled(true); // Odblokowanie wczytywania

    // Przyciski sieciowe (odkomentowane)
    ui->btn_ConnectServer->setEnabled(true);
    ui->btn_ConnectClient->setEnabled(true);
    ui->btn_Disconnect->setEnabled(false); // Blokujemy rozłączanie, bo już jesteśmy rozłączeni
    //ui->polaczenie_show->setChecked(false);
    ui->polaczenie_show->setVisible(false);
    ui->symulacja_wyrabianie->setVisible(false);
    syncGUIParameters(); // Przywróci poprawne disabled/enabled dla niektórych przycisków
}

void MainWindow::setNetworkModeObject() {
    // Zablokuj wszystko oprócz przełączania w tryb stacjonarny i panelu ARX
    ui->PID_wzmocnienie->setEnabled(false);
    ui->PID_T_i->setEnabled(false);
    ui->PID_T_d->setEnabled(false);
    ui->PID_calk_zew->setEnabled(false);
    ui->PID_calk_wew->setEnabled(false);
    ui->PID_reset_uchyb_pamieci->setEnabled(false);

    ui->amplitude->setEnabled(false);
    ui->gen_offset_spinBox->setEnabled(false);
    ui->gen_period_spinBox->setEnabled(false);
    ui->gen_filling_spinBox->setEnabled(false);
    ui->gen_activation_time->setEnabled(false);
    ui->sinusRadiobtn->setEnabled(false);
    ui->rectangleRadioBtn->setEnabled(false);

    ui->SIM_start->setEnabled(false); // Obiekt reaguje tylko na Regulator
    ui->SIM_reset->setEnabled(false);
    ui->SIM_DELAY->setEnabled(false);

    ui->FILE_LOAD->setEnabled(false); // Obiekt pobiera config z sieci, nie z pliku
    ui->polaczenie_show->setChecked(true);
    // Przyciski sieciowe (odkomentowane)
    ui->btn_ConnectServer->setEnabled(false);
    ui->btn_ConnectClient->setEnabled(false);
    ui->btn_Disconnect->setEnabled(true); // Aktywne tylko rozłączanie
    ui->symulacja_wyrabianie->setVisible(false);
    ui->polaczenie_show->setVisible(true);

    ui->lbl_packets_lost->setVisible(false);
}

void MainWindow::setNetworkModeRegulator() {
    // Zablokuj tylko modyfikacje ARX
    ui->ARX_u_top_border->setEnabled(false);
    ui->ARX_u_bottom_border->setEnabled(false);
    ui->ARX_y_top_border->setEnabled(false);
    ui->ARX_y_bottom_border->setEnabled(false);
    ui->btn_ARX_ToggleU->setEnabled(false);
    ui->btn_ARX_ToggleY->setEnabled(false);
    ui->OPEN_ARX_SIDEPANEL->setEnabled(false);
    ui->line_IPAddress->setEnabled(false);
    // Przyciski sieciowe (odkomentowane)
    ui->btn_ConnectServer->setEnabled(false);
    ui->btn_ConnectClient->setEnabled(false);
    ui->btn_Disconnect->setEnabled(true); // Aktywne tylko rozłączanie
    ui->symulacja_wyrabianie->setVisible(true);

    ui->lbl_packets_lost->setVisible(true);
}

// ==========================================
// Logika Główna (Aktualizacja GUI)
// ==========================================

void MainWindow::updateGUIState()
{
    double time = services_main->getCurrentSimulationTime();
    double w = services_main->getCurrentW(); // Wartość zadana
    double y = services_main->getCurrentY(); // Wyjście (regulowana)
    double u = services_main->getCurrentU(); // Sterowanie
    double u_sat = services_main->getCurrentUSat(); // Sterowanie po nasyceniu
    double e = services_main->getCurrentE(); // Uchyb

    ui->SIM_TIME->setText(QString::number(time, 'f', 2) + " s");

    // Wykres W i Y
    wykresWY->add_point(0, time, w);
    wykresWY->add_point(1, time, y);

    // Wykres E
    wykresE->add_point(0, time, e);

    // Wykres U
    wykresU->add_point(0, time, u_sat);
    wykresU->add_point(1, time, u);

    // Wykres PID
    wykresPID->add_point(0, time, services_main->get_PID_P());
    wykresPID->add_point(1, time, services_main->get_PID_I());
    wykresPID->add_point(2, time, services_main->get_PID_D());
}

// ==========================================
// Panel: Symulacja i Wykresy (Lewa strona)
// ==========================================

void MainWindow::on_SIM_start_clicked()
{
    currentPacketId = 0;
    ostatnioOdebranyPacketId = 0;
    pakietyOdebrane = 0;    // <-- zerowanie
    pakietyStracone = 0;    // <-- zerowanie
    ui->lbl_packets_received->setText("0");
    ui->lbl_packets_lost->setText("0");

    currentPacketId = 0;
    ostatnioOdebranyPacketId=0;
    services_main->set_ARX_U_borders(ui->ARX_u_top_border->value(), ui->ARX_u_bottom_border->value());
    services_main->set_ARX_Y_borders(ui->ARX_y_top_border->value(), ui->ARX_y_bottom_border->value());

    int interval_ms = ui->SIM_DELAY->value();

    services_main->startSimulation(interval_ms);
    ui->SIM_start->setEnabled(false);
    ui->SIM_stop->setEnabled(true);
}


void MainWindow::on_SIM_stop_clicked()
{
    services_main->stopSimulation();
    ui->SIM_start->setEnabled(true);
    ui->SIM_stop->setEnabled(false);
}

void MainWindow::on_SIM_reset_clicked()
{
    services_main->resetSimulation();
    pakietyOdebrane = 0;    // <-- zerowanie
    pakietyStracone = 0;    // <-- zerowanie
    ui->lbl_packets_received->setText("0");
    ui->lbl_packets_lost->setText("0");

    services_main->resetSimulation();

    services_main->set_ARX_U_borders(ui->ARX_u_top_border->value(), ui->ARX_u_bottom_border->value());
    services_main->set_ARX_Y_borders(ui->ARX_y_top_border->value(), ui->ARX_y_bottom_border->value());

    wykresWY->clear();
    wykresE->clear();
    wykresU->clear();
    wykresPID->clear();

    wykresWY->add_series("Wartość Zadana (W)", Qt::red, false);
    wykresWY->add_series("Wyjście Obiektu (Y)", Qt::blue, false);

    wykresE->add_series("Uchyb", Qt::darkGreen);

    wykresU->add_series("Sterowanie po nasyceniu", Qt::darkMagenta);
    wykresU->add_series("Sterowanie", Qt::magenta);
    wykresU->reverse_legend_order();


    wykresPID->add_series("P", Qt::red);
    wykresPID->add_series("I", Qt::green);
    wykresPID->add_series("D", Qt::blue);

    if (ui->rectangleRadioBtn->isChecked()) {
        wykresWY->setStepStyle(0, true);
    }

    ui->SIM_start->setEnabled(true);
    ui->SIM_stop->setEnabled(false);
    updateGUIState();
}

void MainWindow::on_SIM_DELAY_editingFinished()
{
    if (isSyncing) return;
    int new_interval = ui->SIM_DELAY->value();

    if(services_main->isSimulationRunning()){
        services_main->stopSimulation();
        services_main->startSimulation(new_interval);
    }
    double currentPeriod = ui->gen_period_spinBox->value();
    services_main->set_Generator_PeriodT(new_interval, currentPeriod);

    sendConfigIfConnected();
}

void MainWindow::on_SIM_PLOT_AREA_editingFinished()
{
    double time_window = ui->SIM_PLOT_AREA->value();
    wykresWY->setTimeWindow(time_window);
    wykresE->setTimeWindow(time_window);
    wykresU->setTimeWindow(time_window);
    wykresPID->setTimeWindow(time_window);
}

// ==========================================
// Panel: Pliki (Zapis/Odczyt)
// ==========================================

void MainWindow::on_FILE_SAVE_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Zapisz konfigurację"),
                                                    "",
                                                    tr("Pliki JSON (*.json);;Wszystkie pliki (*)"));

    if (fileName.isEmpty()) return; // Anulowano

    if (!fileName.endsWith(".json")) fileName += ".json";

    services_main->saveConfiguration(fileName);
}

void MainWindow::on_FILE_LOAD_clicked() {
    QString fileName = QFileDialog::getOpenFileName(this, tr("Wczytaj konfigurację"), "", tr("Pliki JSON (*.json);;Wszystkie pliki (*)"));

    if (fileName.isEmpty()) return;

    services_main->loadConfiguration(fileName);
    // Kiedy plik zaladuje konfiguracje, chcemy ja również wysłać (jeśli połączono)
    sendConfigIfConnected();
}

void MainWindow::syncGUIParameters()
{
    isSyncing = true; // Flaga zapobiegająca odesłaniu przychodzących sygnałów

    ui->amplitude->setValue(services_main->get_Generator_Amplitude());
    ui->gen_offset_spinBox->setValue(services_main->get_Generator_Offset());
    ui->gen_period_spinBox->setValue(services_main->get_Generator_RealPeriod());
    ui->gen_filling_spinBox->setValue(services_main->get_Generator_Filling());
    ui->gen_activation_time->setValue(services_main->get_Generator_ActivationTime());

    if (services_main->get_Generator_Type() == SignalType::SINUSOIDAL) {
        ui->sinusRadiobtn->setChecked(true);
        on_sinusRadiobtn_clicked();
    } else {
        ui->rectangleRadioBtn->setChecked(true);
        on_rectangleRadioBtn_clicked();
    }

    ui->ARX_u_bottom_border->setValue(services_main->get_ARX_U_border_bottom());
    ui->ARX_u_top_border->setValue(services_main->get_ARX_U_border_top());
    ui->ARX_y_bottom_border->setValue(services_main->get_ARX_Y_border_bottom());
    ui->ARX_y_top_border->setValue(services_main->get_ARX_Y_border_top());
    ui->btn_ARX_ToggleU->setChecked(services_main->get_ARX_EnableBordersU());
    ui->btn_ARX_ToggleY->setChecked(services_main->get_ARX_EnableBordersY());

    updateButtonStyle(ui->btn_ARX_ToggleU);
    updateButtonStyle(ui->btn_ARX_ToggleY);

    ui->PID_wzmocnienie->setValue(services_main->get_PID_ProportionalGain());
    ui->PID_T_i->setValue(services_main->get_PID_IntegralTime());
    ui->PID_T_d->setValue(services_main->get_PID_DerivitiveTime());

    updatePIDButtonsState();

    isSyncing = false; // Odblokowanie
}

// ==========================================
// Panel: Generator (Dolny panel - lewo)
// ==========================================

void MainWindow::on_sinusRadiobtn_clicked()
{
    if(ui->sinusRadiobtn->isChecked()) {
        services_main->set_Generator_SignalType(SignalType::SINUSOIDAL);

        if(wykresWY) wykresWY->setStepStyle(0, false);

    }
    ui->gen_filling_spinBox->setEnabled(false);

    if(!isSyncing) sendConfigIfConnected();
}

void MainWindow::on_rectangleRadioBtn_clicked()
{
    if(ui->rectangleRadioBtn->isChecked()) {
        services_main->set_Generator_SignalType(SignalType::RECTANGULAR);

        if(wykresWY) wykresWY->setStepStyle(0, true);
    }
    // Jesli tryb object, powinnismy zachowac wylaczona kontrolke
    if (currentMode != Services::NETWORK_CLIENT) ui->gen_filling_spinBox->setEnabled(true);

    if(!isSyncing) sendConfigIfConnected();
}

void MainWindow::on_amplitude_editingFinished()
{
    if(isSyncing) return;
    services_main->set_Generator_AmplitudeA(ui->amplitude->value());
    sendConfigIfConnected();
}

void MainWindow::on_gen_offset_spinBox_editingFinished()
{
    if(isSyncing) return;
    services_main->set_Generator_FixedComponentS(ui->gen_offset_spinBox->value());
    sendConfigIfConnected();
}

void MainWindow::on_gen_period_spinBox_editingFinished()
{
    if(isSyncing) return;
    int interval_ms = ui->SIM_DELAY->value();
    double period_s = ui->gen_period_spinBox->value();
    services_main->set_Generator_PeriodT(interval_ms, period_s);
    sendConfigIfConnected();
}

void MainWindow::on_gen_filling_spinBox_editingFinished()
{
    if(isSyncing) return;
    double filling = ui->gen_filling_spinBox->value();
    services_main->set_Generator_Filling(filling);
    sendConfigIfConnected();
}

void MainWindow::on_gen_activation_time_editingFinished()
{
    if(isSyncing) return;
    services_main->set_Generator_ActivationTime(ui->gen_activation_time->value());
    sendConfigIfConnected();
}

// ==========================================
// Panel: Granice ARX (Dolny panel - środek)
// ==========================================

void MainWindow::on_OPEN_ARX_SIDEPANEL_clicked()
{
    if (arxDialog == nullptr) {
        arxDialog = new Dialog(services_main, this);
        connect(arxDialog, &Dialog::arx_changed,this, &MainWindow::sendConfigIfConnected);
        arxDialog->setAttribute(Qt::WA_DeleteOnClose);


        connect(arxDialog, &QObject::destroyed, this, [=]() {
            arxDialog = nullptr;
        });

        arxDialog->show();
    }
    else {
        arxDialog->raise();
        arxDialog->activateWindow();
        sendConfigIfConnected();
    }
}

void MainWindow::on_ARX_u_top_border_editingFinished()
{
    if(isSyncing) return;
    services_main->set_ARX_U_borders(ui->ARX_u_top_border->value(), ui->ARX_u_bottom_border->value());
    syncGUIParameters();
    sendConfigIfConnected();
}

void MainWindow::on_ARX_u_bottom_border_editingFinished()
{
    if(isSyncing) return;
    services_main->set_ARX_U_borders(ui->ARX_u_top_border->value(), ui->ARX_u_bottom_border->value());
    syncGUIParameters();
    sendConfigIfConnected();
}

void MainWindow::on_ARX_y_top_border_editingFinished()
{
    if(isSyncing) return;
    services_main->set_ARX_Y_borders(ui->ARX_y_top_border->value(), ui->ARX_y_bottom_border->value());
    syncGUIParameters();
    sendConfigIfConnected();
}

void MainWindow::on_ARX_y_bottom_border_editingFinished()
{
    if(isSyncing) return;
    services_main->set_ARX_Y_borders(ui->ARX_y_top_border->value(), ui->ARX_y_bottom_border->value());
    syncGUIParameters();
    sendConfigIfConnected();
}

void MainWindow::updateButtonStyle(QPushButton* btn) {
    if (btn->isChecked()) {
        // STAN WŁĄCZONY: Jasna zieleń, pogrubiony tekst
        btn->setStyleSheet("background-color: #90EE90; color: black; font-weight: bold; border: 2px solid green;");
        btn->setText("Granica: WŁ");

    } else {
        // STAN WYŁĄCZONY: Szary, zwykły tekst
        btn->setStyleSheet("background-color: #D3D3D3; color: grey;");
        btn->setText("Granica: WYŁ");
    }
}

void MainWindow::on_btn_ARX_ToggleU_toggled(bool checked)
{
    if(isSyncing) return;
    services_main->set_ARX_EnableBordersU(checked);
    updateButtonStyle(ui->btn_ARX_ToggleU);
    sendConfigIfConnected();
}

void MainWindow::on_btn_ARX_ToggleY_toggled(bool checked)
{
    if(isSyncing) return;
    services_main->set_ARX_EnableBordersY(checked);
    updateButtonStyle(ui->btn_ARX_ToggleY);
    sendConfigIfConnected();
}

// ==========================================
// Panel: Regulator PID (Dolny panel - prawo)
// ==========================================

void MainWindow::on_PID_wzmocnienie_editingFinished()
{
    if(isSyncing) return;
    services_main->set_PID_ProportionalGain(ui->PID_wzmocnienie->value());
    sendConfigIfConnected();
}

void MainWindow::on_PID_T_i_editingFinished()
{
    if(isSyncing) return;
    services_main->set_PID_IntegralTime(ui->PID_T_i->value());
    sendConfigIfConnected();
}

void MainWindow::on_PID_T_d_editingFinished()
{
    if(isSyncing) return;
    services_main->set_PID_DerivitiveTime(ui->PID_T_d->value());
    sendConfigIfConnected();
}

void MainWindow::on_PID_calk_zew_clicked()
{
    services_main->set_PID_IntegrationMethod(RegulatorPID::LiczCalk::Zew);
    updatePIDButtonsState();
    if(!isSyncing) sendConfigIfConnected();
}

void MainWindow::on_PID_calk_wew_clicked()
{
    services_main->set_PID_IntegrationMethod(RegulatorPID::LiczCalk::Wew);
    updatePIDButtonsState();
    if(!isSyncing) sendConfigIfConnected();
}

void MainWindow::on_PID_reset_uchyb_pamieci_clicked()
{
    services_main->PID_reset_memory();
    // Tutaj reset pamieci - nie musimy chyba wysylac calego configu, to akcja jednorazowa,
    // chociaz w pozniejszym etapie bedzie trzeba wyslac ramkę sterującą symulacją (binarnie).
}

void MainWindow::updatePIDButtonsState()
{
    auto currentMode = services_main->get_PID_IntegrationMethod();
    bool isWew = (currentMode == RegulatorPID::LiczCalk::Wew);

    QString activeStyle = "background-color: #90EE90; color: black; font-weight: bold; border: 2px solid green;";
    QString inactiveStyle = "background-color: #D3D3D3; color: grey; border: 1px solid gray;";

    if (isWew) {
        ui->PID_calk_wew->setStyleSheet(activeStyle);
        // Jesli w trybie klienta, te kontrolki sa calkowicie wylaczone
        if(this->currentMode != Services::NETWORK_CLIENT) ui->PID_calk_wew->setEnabled(false);

        ui->PID_calk_zew->setStyleSheet(inactiveStyle);
        if(this->currentMode != Services::NETWORK_CLIENT) ui->PID_calk_zew->setEnabled(true);
    } else {
        ui->PID_calk_wew->setStyleSheet(inactiveStyle);
        if(this->currentMode != Services::NETWORK_CLIENT) ui->PID_calk_wew->setEnabled(true);

        ui->PID_calk_zew->setStyleSheet(activeStyle);
        if(this->currentMode != Services::NETWORK_CLIENT) ui->PID_calk_zew->setEnabled(false);
    }
}
